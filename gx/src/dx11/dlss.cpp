// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include <iostream>

namespace key::gx {
static const char* ModeName(DlssMode mode) {
    switch (mode) {
    case DlssMode::Quality: return "DLSS SR Quality";
    case DlssMode::Balanced: return "DLSS SR Balanced";
    case DlssMode::Performance: return "DLSS SR Performance";
    case DlssMode::Dlaa: return "DLAA";
    default: return "Off";
    }
}
}

#ifdef GX_STREAMLINE
#include "dlss_shader.h"
#include "motion_shader.h"
#include <d3d11_1.h>
#include <filesystem>
#include <format>
#include <sl.h>
#include <sl_dlss.h>
#include <sl_security.h>

namespace key::gx {
namespace {
using dx11::Check;

void Require(sl::Result result, const char* operation) {
    if (result != sl::Result::eOk)
        throw std::runtime_error(std::format("{} failed (Streamline {})", operation, int(result)));
}

float Halton(unsigned n, unsigned base) {
    float sum = 0, weight = 1;
    for (; n; n /= base) {
        weight /= base;
        sum += weight * (n % base);
    }
    return sum - .5f;
}

// Streamline can overwrite the immediate context, including bindings the GX
// batcher only sets once. Restore those on failure as well as on success.
struct Isolate {
    ID3D11DeviceContext1* context;
    ComPtr<ID3DDeviceContextState> saved;
    Isolate(ID3D11DeviceContext1* ctx, ID3DDeviceContextState* state) : context(ctx) {
        context->SwapDeviceContextState(state, &saved);
    }
    ~Isolate() {
        context->ClearState();
        context->SwapDeviceContextState(saved.Get(), nullptr);
    }
};
}

struct D3D11Renderer::Impl::Dlss {
    explicit Dlss(DlssMode mode) : mode(mode) {}
    DlssMode mode;
    HMODULE module{};
    bool initialized{}, failed{}, reset = true;
    uint32_t frame{};
    sl::ViewportHandle viewport{0};
    PFun_slShutdown* shutdown{};
    PFun_slGetNewFrameToken* newFrame{};
    PFun_slSetConstants* setConstants{};
    PFun_slSetTagForFrame* setTags{};
    PFun_slEvaluateFeature* evaluate{};
    PFun_slFreeResources* release{};
    PFun_slDLSSGetOptimalSettings* optimal{};
    PFun_slDLSSSetOptions* configure{};

    ComPtr<ID3D11DeviceContext1> ctx;
    ComPtr<ID3DDeviceContextState> state;
    ComPtr<ID3D11ComputeShader> prepare[2];
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Resource> zSource;
    ComPtr<ID3D11Texture2D> zCopy;
    ComPtr<ID3D11ShaderResourceView> zView;
    dx11::Surface color, depth, motion, output, luma, history;

    ~Dlss() {
        if (output.texture) release(sl::kFeatureDLSS, viewport);
        if (initialized) shutdown();
        if (module) FreeLibrary(module);
    }

    template<class T> T* Load(const char* name) {
        auto* fn = reinterpret_cast<T*>(GetProcAddress(module, name));
        if (!fn) throw std::runtime_error(std::format("Missing {}", name));
        return fn;
    }

    void Init(Impl& gpu, DXGI_ADAPTER_DESC desc, ComPtr<IDXGIFactory>& factory) {
        wchar_t path[32768];
        const DWORD length = GetModuleFileNameW(nullptr, path, std::size(path));
        if (!length || length >= std::size(path)) throw std::runtime_error("Unknown executable path");
        const auto dir = std::filesystem::path(path).parent_path() / L"dlss";
        const auto dll = dir / L"sl.interposer.dll";
        if (!std::filesystem::is_regular_file(dll) || !sl::security::verifyEmbeddedSignature(dll.c_str()))
            throw std::runtime_error("Missing or untrusted dlss/sl.interposer.dll");
        module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::runtime_error("Cannot load sl.interposer.dll");
        shutdown = Load<PFun_slShutdown>("slShutdown");
        release = Load<PFun_slFreeResources>("slFreeResources");
        newFrame = Load<PFun_slGetNewFrameToken>("slGetNewFrameToken");
        setConstants = Load<PFun_slSetConstants>("slSetConstants");
        setTags = Load<PFun_slSetTagForFrame>("slSetTagForFrame");
        evaluate = Load<PFun_slEvaluateFeature>("slEvaluateFeature");
        const auto* plugins = dir.c_str();
        sl::Preferences pref{};
        pref.renderAPI = sl::RenderAPI::eD3D11;
        pref.engineVersion = "1.0";
        pref.projectId = "c74f384c-612a-46a5-90c2-d7fe90a64b30";
        pref.featuresToLoad = &sl::kFeatureDLSS;
        pref.numFeaturesToLoad = 1;
        pref.pathsToPlugins = &plugins;
        pref.numPathsToPlugins = 1;
        pref.flags = sl::PreferenceFlags::eUseManualHooking | sl::PreferenceFlags::eUseDXGIFactoryProxy |
                     sl::PreferenceFlags::eUseFrameBasedResourceTagging;
        pref.logMessageCallback = [](sl::LogType type, const char* msg) {
            if (type == sl::LogType::eError) std::cerr << "[Streamline] " << msg << '\n';
        };
        Require(Load<PFun_slInit>("slInit")(pref, sl::kSDKVersion), "slInit");
        initialized = true;
        sl::AdapterInfo info{};
        info.deviceLUID = reinterpret_cast<uint8_t*>(&desc.AdapterLuid);
        info.deviceLUIDSizeInBytes = sizeof(LUID);
        Require(Load<PFun_slIsFeatureSupported>("slIsFeatureSupported")(sl::kFeatureDLSS, info), "DLSS support");
        Require(Load<PFun_slSetD3DDevice>("slSetD3DDevice")(gpu.device.Get()), "slSetD3DDevice");
        auto* get = Load<PFun_slGetFeatureFunction>("slGetFeatureFunction");
        void* fn{};
        Require(get(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", fn), "DLSS optimal settings API");
        optimal = reinterpret_cast<PFun_slDLSSGetOptimalSettings*>(fn);
        Require(get(sl::kFeatureDLSS, "slDLSSSetOptions", fn), "DLSS options API");
        configure = reinterpret_cast<PFun_slDLSSSetOptions*>(fn);

        ComPtr<ID3D11Device1> device;
        Check(gpu.device.As(&device), "Query D3D11.1");
        Check(gpu.context.As(&ctx), "Query D3D11.1 context");
        auto level = device->GetFeatureLevel();
        Check(device->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device),
                                                nullptr, &state), "Create DLSS context state");
        D3D11_BUFFER_DESC cb{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER};
        Check(device->CreateBuffer(&cb, nullptr, &constants), "Create DLSS constants");

        // Create the swap chain through the proxy so Present retires SL's frame tags.
        auto* upgrade = Load<PFun_slUpgradeInterface>("slUpgradeInterface");
        Require(upgrade(reinterpret_cast<void**>(factory.GetAddressOf())), "slUpgradeInterface");
    }

    void CreateDepth(Impl& gpu) {
        // Copy D32 to a typeless resource without changing the original DSV.
        gpu.depthView->GetResource(&zSource);
        D3D11_TEXTURE2D_DESC z{};
        gpu.target->GetDesc(&z);
        z.Format = DXGI_FORMAT_R32_TYPELESS;
        z.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Check(gpu.device->CreateTexture2D(&z, nullptr, &zCopy), "Create DLSS depth copy");
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = z.SampleDesc.Count == 1 ? D3D11_SRV_DIMENSION_TEXTURE2D : D3D11_SRV_DIMENSION_TEXTURE2DMS;
        srv.Texture2D.MipLevels = 1;
        Check(gpu.device->CreateShaderResourceView(zCopy.Get(), &srv, &zView), "Create DLSS depth SRV");
    }

    void Discard() {
        if (output.texture) {
            Require(release(sl::kFeatureDLSS, viewport), "slFreeResources");
            output = {};
        }
        color = depth = motion = luma = history = {};
        reset = true;
    }

    void Resize(Impl& gpu, UINT w, UINT h) {
        Discard();
        if (!zView) CreateDepth(gpu);
        sl::DLSSOptions options{};
        switch (mode) {
        case DlssMode::Quality: options.mode = sl::DLSSMode::eMaxQuality; break;
        case DlssMode::Balanced: options.mode = sl::DLSSMode::eBalanced; break;
        case DlssMode::Performance: options.mode = sl::DLSSMode::eMaxPerformance; break;
        case DlssMode::Dlaa: options.mode = sl::DLSSMode::eDLAA; break;
        default: throw std::logic_error("No reconstruction mode selected");
        }
        options.outputWidth = w;
        options.outputHeight = h;
        options.colorBuffersHDR = sl::eFalse;
        options.useAutoExposure = sl::eTrue;
        sl::DLSSOptimalSettings settings{};
        Require(optimal(options, settings), "slDLSSGetOptimalSettings");
        const UINT iw = settings.optimalRenderWidth, ih = settings.optimalRenderHeight;
        if (mode == DlssMode::Dlaa && (iw != w || ih != h))
            throw std::runtime_error("DLAA requires matching input and output dimensions");
        if (!iw || !ih || iw > w || ih > h) throw std::runtime_error("Invalid DLSS input dimensions");
        Require(configure(viewport, options), "slDLSSSetOptions");
        color = gpu.CreateSurface(iw, ih);
        depth = gpu.CreateSurface(iw, ih, DXGI_FORMAT_R32_FLOAT);
        motion = gpu.CreateSurface(iw, ih, DXGI_FORMAT_R16G16_FLOAT);
        luma = gpu.CreateSurface(iw, ih, DXGI_FORMAT_R32_FLOAT);
        history = gpu.CreateSurface(iw, ih, DXGI_FORMAT_R32_FLOAT);
        output = gpu.CreateSurface(w, h);
        reset = true;
    }

    ID3D11Texture2D* Run(Impl& gpu, UINT w, UINT h) {
        Isolate isolated(ctx.Get(), state.Get());
        auto& shader = prepare[bool(gpu.motionTarget)];
        if (!shader) {
            std::string source;
            if (gpu.motionTarget) source = std::string("#define GEOMETRY_MOTION 1\n") + dx11::motionShader;
            source += dx11::dlssShader;
            gpu.ComputeShader("Prepare", shader, source.c_str());
        }
        if (w != output.width || h != output.height) Resize(gpu, w, h);
        const auto phases = unsigned(8.0 * w * h / (double(color.width) * color.height) + .5);
        const unsigned phase = frame % phases + 1;
        struct Params { float x, y; UINT samples, reset; };
        const Params params{Halton(phase, 2), Halton(phase, 3), gpu.quality.samples, reset};
        ctx->UpdateSubresource(constants.Get(), 0, nullptr, &params, 0, 0);
        ctx->CopyResource(zCopy.Get(), zSource.Get());
        ID3D11ShaderResourceView* inputs[]{gpu.source.Get(), nullptr, nullptr, history.view.Get()};
        inputs[params.samples == 1 ? 1 : 2] = zView.Get();
        ID3D11UnorderedAccessView* outputs[]{color.output.Get(), depth.output.Get(), motion.output.Get(), luma.output.Get()};
        auto* sampler = gpu.Sampler(16);
        ctx->CSSetShader(shader.Get(), nullptr, 0);
        ctx->CSSetSamplers(0, 1, &sampler);
        ctx->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
        ctx->CSSetShaderResources(0, 4, inputs);
        if (gpu.motionTarget) gpu.BindMotionInputs();
        ctx->CSSetUnorderedAccessViews(0, 4, outputs, nullptr);
        ctx->Dispatch((color.width+7)/8, (color.height+7)/8, 1);
        ctx->ClearState();

        // The flattened GX image is a screen-space plane, not a single 3D camera.
        sl::Constants c{};
        sl::float4x4 identity{{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
        c.cameraViewToClip = c.clipToCameraView = c.clipToPrevClip = c.prevClipToClip = identity;
        c.cameraPos = {0,0,0};
        c.cameraUp = {0,1,0};
        c.cameraRight = {1,0,0};
        c.cameraFwd = {0,0,1};
        c.cameraNear = 0;
        c.cameraFar = 1;
        c.cameraFOV = 1.5707963f;
        c.cameraAspectRatio = float(w)/h;
        c.orthographicProjection = c.cameraMotionIncluded = sl::eTrue;
        c.depthInverted = c.motionVectors3D = sl::eFalse;
        c.jitterOffset = {params.x, params.y};
        c.mvecScale = {1.f/color.width, 1.f/color.height};
        c.reset = reset ? sl::eTrue : sl::eFalse;

        sl::FrameToken* token{};
        Require(newFrame(token, &frame), "slGetNewFrameToken");
        constexpr auto tex = sl::ResourceType::eTex2d;
        sl::Resource in{tex,color.texture.Get()}, out{tex,output.texture.Get()};
        sl::Resource z{tex,depth.texture.Get()}, mv{tex,motion.texture.Get()};
        const sl::ResourceTag tags[]{
            {&in, sl::kBufferTypeScalingInputColor, sl::eValidUntilPresent},
            {&out, sl::kBufferTypeScalingOutputColor, sl::eValidUntilPresent},
            {&z, sl::kBufferTypeDepth, sl::eValidUntilPresent},
            {&mv, sl::kBufferTypeMotionVectors, sl::eValidUntilPresent}
        };
        Require(setConstants(c, *token, viewport), "slSetConstants");
        Require(setTags(*token, viewport, tags, std::size(tags), ctx.Get()), "slSetTagForFrame");
        const sl::BaseStructure* args[]{&viewport};
        Require(evaluate(sl::kFeatureDLSS, *token, args, std::size(args), ctx.Get()), "slEvaluateFeature");
        if (reset) std::cerr << std::format("[gx] {} active {}x{} -> {}x{} (experimental)\n",
                                            ModeName(mode), color.width, color.height, w, h);
        reset = false;
        ++frame;
        ++gpu.stats.dlssFrames;
        if (mode == DlssMode::Dlaa) ++gpu.stats.dlaaFrames;
        gpu.presentation = {DlssStatus::Active, mode, color.width, color.height, w, h, bool(gpu.motionTarget)};
        std::swap(luma, history);
        return output.texture.Get();
    }
};

void D3D11Renderer::Impl::InitDlss(IDXGIAdapter* adapter, ComPtr<IDXGIFactory>& factory, DlssMode mode) {
    try {
        DXGI_ADAPTER_DESC desc{};
        Check(adapter->GetDesc(&desc), "Query DLSS adapter");
        if (desc.VendorId != 0x10de) throw std::runtime_error("D3D11 adapter is not NVIDIA");
        auto session = std::make_shared<Dlss>(mode);
        session->Init(*this, desc, factory);
        dlss = std::move(session);
    } catch (const std::exception& e) {
        std::cerr << "[gx] " << ModeName(mode) << " unavailable, using standard presentation: " << e.what() << '\n';
    }
}

void D3D11Renderer::Impl::ChangeDlss(DlssMode mode, bool geometry) {
    try {
        if (mode != dlss->mode || dlss->failed) dlss->Discard();
        dlss->mode = mode;
        dlss->reset = true;
        dlss->failed = false;
        if (mode == DlssMode::Off) {
            dlss->zCopy.Reset();
            dlss->zView.Reset();
            dlss->zSource.Reset();
        }
        SwitchMotion(geometry);
    } catch (const std::exception& e) {
        dlss->failed = true;
        std::cerr << "[gx] Cannot change reconstruction mode: " << e.what() << '\n';
    }
}

ID3D11Texture2D* D3D11Renderer::Impl::EvaluateDlss(UINT w, UINT h) {
    presentation.status = DlssStatus::Failed;
    if (dlss->failed) return nullptr;
    if (w < 640 || h < 360 || IsIconic(window)) {
        dlss->reset = true;
        presentation.status = DlssStatus::Paused;
        return nullptr;
    }
    try {
        return dlss->Run(*this, w, h);
    } catch (const std::exception& e) {
        dlss->failed = true;
        std::cerr << "[gx] " << ModeName(dlss->mode) << " failed, using standard presentation: " << e.what() << '\n';
        return nullptr;
    }
}
}
#else
namespace key::gx {
void D3D11Renderer::Impl::InitDlss(IDXGIAdapter*, ComPtr<IDXGIFactory>&, DlssMode mode) {
    std::cerr << "[gx] " << ModeName(mode) << " unavailable, build with GX_STREAMLINE_SDK. Using standard presentation.\n";
}
ID3D11Texture2D* D3D11Renderer::Impl::EvaluateDlss(UINT, UINT) { return nullptr; }
void D3D11Renderer::Impl::ChangeDlss(DlssMode, bool) {}
}
#endif
