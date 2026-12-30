// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "audio_output.h"
#include "window.h"
#include "runtime/rk5e01/engine_trace.h"
#include "runtime/rk5e01/ultrawide.h"
#include "gx/display.h"
#include "gx/profile.h"
#include "gx_audit/audit.h"
#include "gx_audit/probe.h"
#include "runtime/boot_memory.h"
#include "runtime/boot/clock.h"
#include "runtime/cpu.h"
#include "runtime/crash_report.h"
#include "runtime/devices/ax_mailbox.h"
#include "runtime/devices/interrupts.h"
#include "runtime/devices/video_si.h"
#include "runtime/devices/wpad.h"
#include "runtime/gx_fifo.h"
#include "runtime/memory.h"
#include "runtime/pos_matrix.h"
#include "runtime/services/ios_bridge.h"
#include "runtime/threading/continuations.h"
#include "runtime/threading/scheduler.h"
#include "runtime/rk5e01.h"
#include "runtime/rk5e01/stage.h"
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <string_view>

// The generated game target already links this sorted guest address map.
extern "C" {
extern const uint32_t kGuestMapSymbolCount;
extern const uint32_t kGuestMapSymbolAddresses[];
extern const char* const kGuestMapSymbolNames[];
}

namespace {
using namespace key::runtime;
using key::gx::DlssMode;
namespace fs = std::filesystem;
std::array<uint8_t, 128> dspInit;
std::array<uint8_t, 8192> axCode;
AxMailbox ax;
AudioOutput audio;
GamepadInput gamepad;
Settings active;

std::vector<uint8_t> Read(const fs::path& path, size_t limit) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (!file || size < 0 || uint64_t(size) > limit)
        throw std::runtime_error("Missing or oversized boot file: " + path.string());
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
        throw std::runtime_error("Truncated boot file: " + path.string());
    return bytes;
}

BootLayout Load(const fs::path& root) {
    const auto sys = root / "sys";
    auto dol = Read(sys / "main.dol", 9340736);
    std::array<uint8_t, 32> hash;
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, dol.data(), dol.size(), hash.data(), hash.size()) < 0)
        throw std::runtime_error("Cannot hash main.dol");
    std::string digest;
    for (auto byte : hash) digest += std::format("{:02x}", byte);
    if (digest != "a73cd2f5b1768268451aa28efa649bcf95461b25a481fc4b6cd053c941cf9079")
        throw std::runtime_error("Expected RK5E01 Rev 0 main.dol");
    return InitializeBootMemory({std::move(dol), Read(sys / "boot.bin", 0x440), Read(sys / "bi2.bin", 0x2000),
        Read(sys / "fst.bin", 0x100000), Read(root / "tmd.bin", 0x49E4), Read(sys / "apploader.img", 0x100000)});
}

uint8_t* PhysicalRam(uint32_t address, uint32_t size) {
    return address < 0x14000000 ? ResolveGuestRam(address, size) : nullptr;
}

void InitDevices(const fs::path& root, const fs::path& saves, const BootLayout& boot) {
    Interrupts().Reset();
    ResetDevices();
    Clock().Reset();
    Ios().ConfigureNand(saves / "nand", boot.titleId);
    Ios().ConfigureDisc(root, key::runtime::rk5e01::DiscCapacity);
    Ios().ConfigureDiscTitle(root, boot.titleId);
    std::copy_n(Memory::GetPointer(rk5e01::DspInitCode, dspInit.size()), dspInit.size(), dspInit.begin());
    Interrupts().Dsp().Configure(PhysicalRam, [] {
        return std::equal(dspInit.begin(), dspInit.end(), Memory::GetPointer(0x81000000, dspInit.size()));
    }, PPC_ReadTimeBase);
    std::copy_n(Memory::GetPointer(rk5e01::AxMicrocode, axCode.size()), axCode.size(), axCode.begin());
    auto& dsp = Interrupts().Dsp();
    dsp.ConfigureTaskBackend([](const DspTaskImage& task) {
        if (task.length != axCode.size() || task.iram || task.dramLength || task.entry != 0x10) return false;
        auto* data = PhysicalRam(task.address & 0x1FFFFFFF, task.length);
        if (!data || !std::equal(axCode.begin(), axCode.end(), data)) return false;
        ax.Start();
        return true;
    }, [](uint32_t& mail) { return ax.Read(mail); }, [](uint32_t mail) { ax.Send(mail); },
    [] { ax = {}; }, [] { return GetInterruptState().context != 0; });
    dsp.Audio().Configure(PhysicalRam, PPC_ReadTimeBase, [](const uint8_t* data, uint32_t bytes) {
        if (bytes != 32) return false;
        audio.Push(DecodeAudioBlock(std::span<const uint8_t,32>(data, 32)));
        return true;
    });
    Interrupts().ConfigureIpl(saves / "sram.bin", [](uint32_t address, uint32_t size) {
        if ((address & 0x3FFFFFFFu) >= Memory::kMem1Size) throw std::runtime_error("EXI DMA outside MEM1");
        return Memory::GetPointer(address, size);
    }, [] { return uint32_t(PPC_ReadTimeBase() / 60750000); });
}

struct Stop {};

void SaveFrame(const fs::path& path, unsigned width, unsigned height, std::span<const uint8_t> rgba) {
    if (rgba.size() != size_t(width)*height*4) throw std::runtime_error("Invalid frame size");
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = width;
    info.biHeight = -LONG(height);
    info.biPlanes = 1;
    info.biBitCount = 32;
    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + rgba.size();
    out.write(reinterpret_cast<const char*>(&file), sizeof(file));
    out.write(reinterpret_cast<const char*>(&info), sizeof(info));
    std::vector<uint8_t> bgra(rgba.begin(), rgba.end());
    for (size_t i = 0; i < bgra.size(); i += 4) std::swap(bgra[i], bgra[i+2]);
    if (!out.write(reinterpret_cast<const char*>(bgra.data()), bgra.size()))
        throw std::runtime_error("Cannot save display copy");
}

struct Options {
    Settings disk;
    fs::path config;
    bool loadError{};
    unsigned frames = 0;
    bool mute = false;
    DlssMode dlss = DlssMode::Off;
    bool engineTrace = false;
    bool geometryMotion = false, motionDebug = false;
    bool gxAudit = false;
    bool gxProbe = false;
    bool testProfile = false, frameLog = false, vsync = true, syncCopies = false, gxProfile = false;
};

bool MotionOption(MotionSettings& settings, std::string_view name, std::string_view value) {
    const auto source = [&]<class T, size_t N>(T& out, const std::array<const char*, N>& names) {
        static_assert(N == size_t(T::Disabled) + 1);
        const auto it = std::ranges::find(names, value);
        if (it == names.end()) return false;
        out = T(it - names.begin());
        return true;
    };
    const auto number = [&](float& out, float min, float max) {
        const auto end = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, out);
        return parsed.ec == std::errc{} && parsed.ptr == end && out >= min && out <= max;
    };
    if (name == "--tilt") return source(settings.tilt, TiltNames);
    if (name == "--cursor") return source(settings.pointer, PointerNames);
    if (name == "--tilt-gain") return number(settings.tiltGain, .25f, 3);
    if (name == "--cursor-speed") return number(settings.sensitivity, .1f, 5);
    if (name == "--stick-deadzone") return number(settings.stickDeadzone, 0, .9f);
    if (name == "--gyro-deadzone") return number(settings.gyroDeadzone, 0, .1f);
    return false;
}

// CPU wall time between completed XFB copies, including any blocking Present.
// Count FIFO packets and bursts separately; neither is an SDK call count.
struct FrameLog {
    using Clock = std::chrono::steady_clock;
    std::ofstream file;
    Clock::time_point last{};
    uint64_t lastBursts = 0, lastDraws = 0, lastVertices = 0;
    unsigned lastTextures = 0;
    int64_t textureUs = 0, displayUs = 0;

    MatrixStats matrices{};
    WritebackStats writebacks{};
    uint64_t lastCycles{}, lastCpu{};
#ifdef WIICOMPILED_RANGE_PROFILE
    MemoryInline::RangeCounts stackRanges{}, dataRanges{};
#endif
    key::gx::RendererStats renderer{};
    uint64_t lastReads = 0;
    bool detailed = false;
    key::gx::DrawProfile draw;
    std::ofstream layouts, events;
    Clock::time_point boundary{};
    Clock::duration gx{}, longestBurst{}, longestGap{};

    void BeginBurst() {
        const auto now = Clock::now();
        longestGap = std::max(longestGap, now-boundary);
        boundary = now;
    }

    void EndBurst(Clock::time_point now) {
        gx += now-boundary;
        longestBurst = std::max(longestBurst, now-boundary);
        boundary = now;
    }

    void Open(bool profile) {
        detailed = profile;
        fs::create_directories("captures");
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open("captures/frame-times.csv");
        file << "xfb,interval_us,display_copy_us,texture_copy_us,texture_copies,draws,vertices,bursts"
                ",idle_us,max_wait_us,disc_reads,matrices,matrix_fallback,dx_draws,uploads,upload_bytes"
                ",writebacks,writeback_us,full_hits,edge_hits,edge_misses,coarse_misses,thread_cycles,cpu_100ns";
#ifdef WIICOMPILED_RANGE_PROFILE
        file << ",stack_tries,stack_hits,range_tries,range_hits";
#endif
        if (detailed) {
            file << ",gx_us,max_burst_us,max_gap_us,state_us,texture_us,decode_us,upload_us"
                    ",vertex_us,batch_us,bind_us,submit_us,bp_writes,bp_changes,cp_writes,cp_changes"
                    ",xf_words,xf_changes,texture_requests,source_reads,source_bytes,snapshot_hits"
                    ",preparations,binds,indirect_binds,vertex_bytes,composites,composite_hits,tail_changes,gpu_base_composites,index_bytes";
            layouts.exceptions(std::ios::failbit | std::ios::badbit);
            layouts.open("captures/gx-layouts.csv");
            layouts << "xfb,primitive,vcd_low,vcd_high,vat_a,vat_b,vat_c,stages,packets,vertices,expanded\n";
            events.exceptions(std::ios::failbit | std::ios::badbit);
            events.open("captures/gx-writebacks.csv");
            events << "xfb,batch,access,length,destination,bytes,kind,reason,elapsed_ns\n";
            EnableWritebackProfiling(true);
        }
        file << '\n';
    }
    void RecordProfile(unsigned frames) {
        const auto writes = TakeWritebackEvents();
        if (frames > 1) {
            for (auto duration : {gx,longestBurst,longestGap,draw.state,draw.texture,draw.decode,
                                  draw.upload,draw.vertices,draw.batch,draw.bind,draw.submit})
                file << ',' << std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
            file << ',' << draw.bpWrites << ',' << draw.bpChanges << ',' << draw.cpWrites << ',' << draw.cpChanges
                 << ',' << draw.xfWords << ',' << draw.xfChanges << ',' << draw.textureRequests
                 << ',' << draw.sourceReads << ',' << draw.sourceBytes << ',' << draw.snapshotHits
                 << ',' << draw.preparations << ',' << draw.binds << ',' << draw.indirectBinds << ',' << draw.vertexBytes
                 << ',' << draw.composites << ',' << draw.compositeHits << ',' << draw.tailChanges
                 << ',' << draw.gpuBaseComposites << ',' << draw.indexBytes;
            for (const auto& [key,counts] : draw.layouts) {
                layouts << frames;
                for (auto value : key) layouts << ',' << value;
                layouts << ',' << counts.packets << ',' << counts.vertices << ',' << counts.expanded << '\n';
            }
            for (const auto& w : writes)
                events << frames << ',' << w.batch << ',' << w.access << ',' << w.length << ',' << w.destination
                       << ',' << w.bytes << ',' << (w.xfb ? "xfb" : "texture") << ','
                       << (!w.length ? "capacity" : w.overlaps ? "overlap" : "other") << ',' << w.elapsedNs << '\n';
        }
        draw = {};
    }
    void Record(unsigned frames, unsigned textures, const key::gx::Counters& stats,
                key::gx::RendererStats gpu) {
        const auto now = Clock::now();
        // A copy can occur mid-burst. Split the measured interval at the XFB.
        if (detailed) EndBurst(now);
        const auto bursts = GraphicsFifo().ConsumedBursts();
        const auto idle = TakeDeviceWaitStats();
        const auto reads = Ios().Disc()->ReadCount();
        const auto matrix = PositionMatrixStats();
        const auto writes = DeferredWriteStats();
        ULONG64 cycles;
        FILETIME created, exited, kernel, user;
        if (!QueryThreadCycleTime(GetCurrentThread(), &cycles) ||
            !GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user))
            throw std::runtime_error("Cannot sample game thread time");
        const auto cpu = std::bit_cast<uint64_t>(kernel) + std::bit_cast<uint64_t>(user);
        if (frames > 1) {
            file << frames << ',' << std::chrono::duration_cast<std::chrono::microseconds>(now-last).count()
                 << ',' << displayUs << ',' << textureUs << ',' << textures-lastTextures
                 << ',' << stats.draws-lastDraws << ',' << stats.vertices-lastVertices
                 << ',' << bursts-lastBursts << ',' << idle.totalNs/1000 << ',' << idle.longestNs/1000
                 << ',' << reads-lastReads << ',' << matrix.fast-matrices.fast << ',' << matrix.fallback-matrices.fallback
                 << ',' << gpu.draws-renderer.draws << ',' << gpu.uploads-renderer.uploads
                 << ',' << gpu.uploadBytes-renderer.uploadBytes << ',' << writes.copies-writebacks.copies
                 << ',' << (writes.elapsedNs-writebacks.elapsedNs)/1000
                 << ',' << writes.fullHits-writebacks.fullHits << ',' << writes.edgeHits-writebacks.edgeHits
                 << ',' << writes.edgeMisses-writebacks.edgeMisses << ',' << writes.coarseMisses-writebacks.coarseMisses
                 << ',' << cycles-lastCycles << ',' << cpu-lastCpu;
#ifdef WIICOMPILED_RANGE_PROFILE
            file << ',' << MemoryInline::g_stackRanges.tries-stackRanges.tries
                 << ',' << MemoryInline::g_stackRanges.hits-stackRanges.hits
                 << ',' << MemoryInline::g_dataRanges.tries-dataRanges.tries
                 << ',' << MemoryInline::g_dataRanges.hits-dataRanges.hits;
#endif
        }
        if (detailed) RecordProfile(frames);
        if (frames > 1) file << '\n';
        if (detailed) {
            gx = longestBurst = longestGap = {};
            boundary = Clock::now(); // Exclude logging itself from GX time.
        }
        lastReads = reads;
        matrices = matrix;
        writebacks = writes;
        lastCycles = cycles;
        lastCpu = cpu;
#ifdef WIICOMPILED_RANGE_PROFILE
        stackRanges = MemoryInline::g_stackRanges;
        dataRanges = MemoryInline::g_dataRanges;
#endif
        renderer = gpu;
        last = now;
        lastBursts = bursts;
        lastTextures = textures;
        lastDraws = stats.draws;
        lastVertices = stats.vertices;
        textureUs = displayUs = 0;
    }
};

struct Diagnostics {
    key::gx::audit::Report audit;
    CrashReport report{GuestSymbols{{kGuestMapSymbolAddresses,kGuestMapSymbolCount},
                                    {kGuestMapSymbolNames,kGuestMapSymbolCount}}};
    std::string gx;
    std::vector<uint8_t> lastFrame;
    unsigned width{}, height{};

    void Save(const CpuContext& cpu, const Options& options, std::string_view reason) const noexcept {
        try {
            auto text = report.Format(cpu, reason);
            text += std::format("\n[Session]\ntest_profile={} frames_limit={} vsync={} frame_log={} sync_copies={} gx_profile={}\n"
                                "DSP init={} IOS callbacks={} IRQ={} switches={} FIFO bursts={} consumed={}\n",
                options.testProfile,options.frames,options.vsync,options.frameLog,options.syncCopies,options.gxProfile,
                Interrupts().Dsp().InitCount(),
                CompletedIosCallbacks(),DeliveredInterrupts(),ThreadStackSwitches(),GraphicsFifo().Bursts(),
                GraphicsFifo().ConsumedBursts());
            auto path = report.Save("captures/crashes", text + gx);
            std::cerr << "[key] Crash report: " << path.string() << '\n';
            if (!lastFrame.empty()) {
                path.replace_extension(".bmp");
                SaveFrame(path,width,height,lastFrame);
                std::cerr << "[key] Last complete frame: " << path.string() << '\n';
            }
        } catch (const std::exception& e) {
            std::cerr << "[key] Cannot save crash diagnostics: " << e.what() << '\n';
        }
    }
};

void Run(CpuContext& cpu, const Options& options, Diagnostics& diagnostics) {
    const unsigned limit = options.frames;
    const fs::path root = "disc/DATA";
    std::ofstream traceFile;
    std::optional<EngineTrace> trace;
    const auto motion = options.motionDebug ? key::gx::MotionMode::Debug : key::gx::MotionMode::Off;
    bool geometry = options.motionDebug;
    if (options.engineTrace) {
        fs::create_directories("captures");
        traceFile.exceptions(std::ios::badbit | std::ios::failbit);
        traceFile.open("captures/engine-trace.csv");
    }
    if (options.engineTrace || geometry) trace.emplace(options.engineTrace ? &traceFile : nullptr, geometry);
    TranslatedFunctionRegistry::Finalize();
    ResetCpu();
    const auto layout = Load(root);
    auto& launch = stage::Current();
    const fs::path profile = options.testProfile ? "local/test-profile/RK5E01" : "saves/RK5E01";
    InitDevices(root, launch ? launch->CopySave(profile) : profile, layout);
    const GamepadReader poll = [] {
        const auto pad = gamepad.Poll();
        if (Overlay::Chord(pad)) return GamepadState{};
        return pad.Map(active.controls, active.motion, active.calibration);
    };
    ResetWpad(true, active.motion, limit ? nullptr : poll);
    ConfigureWpad(active.motion, active.controls.keys);
    Window window;
    if (limit && active.ultrawide) window.horizontalScale = rk5e01::HorizontalScale(21,9);
    FrameLog log;
    key::gx::D3D11Renderer renderer(640, 480, key::gx::Adapter::Hardware, active.quality, motion);
    std::shared_ptr<key::gx::GpuTexture> starCloth;
    const auto initial = options.motionDebug ? DlssMode::Off : active.dlss;
    const auto feature = initial == DlssMode::Dlaa ? "DLAA" : "DLSS";
    const auto updateMotion = [&](bool enabled) {
        if (geometry == enabled) return;
        geometry = enabled;
        if (trace) trace->SetGeometry(enabled);
        else if (enabled) trace.emplace(nullptr,true);
    };
    if (options.motionDebug) std::cout << "[key] Geometry motion debug\n";
    if (!limit) {
        gamepad.Open();
        window.Open(gamepad, active, options.disk, options.config, options.loadError);
        renderer.AttachWindow(window.hwnd, options.vsync, initial);
        updateMotion(renderer.SetDlss(initial,active.geometryMotion));
        if (geometry && !options.motionDebug) std::cout << "[key] Geometry motion " << feature << " input\n";
        renderer.SetFsr1(active.fsr1);
        const auto& q = active.quality;
        std::cout << std::format("[key] DX11 EFB={}x{} samples={} FXAA={} FSR1={} {} requested={}\n",
                                 renderer.Width() * q.scale, renderer.Height() * q.scale, q.samples, q.fxaa,
                                 active.fsr1, feature, initial != DlssMode::Off);
        if (!options.mute) audio.Open();
        audio.Volume(active.volume);
    }
    rk5e01::ultrawide = {.scale = window.horizontalScale, .boot = true};
    if (options.frameLog) log.Open(options.gxProfile);
    if (options.gxProfile) renderer.SetProfile(&log.draw);
    unsigned frames = 0, textureCopies = 0;
    fs::path screenshot = "captures/boot.bmp";
    std::ofstream draws;
    unsigned packetIndex = 0;
    const auto read = [](uint32_t at, uint32_t length) -> std::span<const uint8_t> {
        if (auto* p = ResolveGuestRam(at, length)) return {p, length};
        return {};
    };
    key::gx::Display::Callbacks callbacks{
        .read = read,
        .copy = [&](const auto& copy, auto rgba) {
            if (!rgba.empty()) {
                auto* dst = PhysicalRam(copy.address, copy.bytes);
                if (!dst) throw std::runtime_error("XFB outside RAM");
                auto pixels = key::gx::EncodeLinearXfb(copy, rgba);
                std::ranges::copy(pixels, dst);
            }
            ++frames;
            if (window.hwnd && rk5e01::ultrawide.NativeFrame() && window.horizontalScale < 1) {
                if (!starCloth) {
                    // BgBackImage's repeating CMPR texture, also available before stage loading.
                    const auto tile = key::gx::TextureImage::Decode(0xE3FCFF);
                    const auto archive = Read(root / "files/gimmick/bgTex.gfa", 1024*1024);
                    const auto rgba = key::gx::audit::ReadGfaTexture(archive,"bgTex.brtex",tile);
                    starCloth = renderer.Upload(tile.width,tile.height,rgba);
                }
                renderer.SetFrameBorder(16.f/9,starCloth);
            }
            rk5e01::ultrawide.NextFrame();
            if (options.engineTrace || geometry) {
                const auto& valid = trace->Frame(frames);
                if (geometry) renderer.SetMotionGroups(valid);
            }
            if (launch && !launch->Loaded()) launch->OnFrame(frames);
            if (frames == limit) {
                SaveFrame(screenshot,copy.width,copy.height,rgba);
                if (options.motionDebug)
                    SaveFrame(screenshot.parent_path() / "motion.bmp",copy.width,copy.height,renderer.ReadMotionDebug());
                if (options.gxProbe) {
                    draws.close();
                    std::cout << "[gx-probe] " << screenshot.parent_path().generic_string() << '\n';
                }
            }
        },
        .token = [](uint16_t token, bool irq) { Pixels().SetToken(token, irq); },
        .finish = [] { Pixels().Finish(); },
        .textureDestination = [&](uint32_t at, uint32_t length) -> std::span<uint8_t> {
            auto* p = PhysicalRam(at, length);
            if (!p) return {};
            ++textureCopies;
            return {p, length};
        },
        .arrayView = GuestRamPage,
        // Guest execution is suspended while a burst and its display lists
        // are expanded synchronously. Display handles writes from EFB copies.
        .textureEpoch = [] { return GraphicsFifo().ConsumedBursts() + 1; }
    };
    if (!limit || active.ultrawide) callbacks.adjustProjection = [&](auto primitive, auto width, auto height, auto vertices) {
        return rk5e01::ultrawide.Project(primitive, width, height, vertices);
    };
    if (options.gxProbe) {
        const auto dir = fs::path("captures") / std::format("gx-probe-{}",std::chrono::steady_clock::now().time_since_epoch().count());
        if (!fs::create_directories(dir)) throw std::runtime_error("Cannot create GX probe directory");
        screenshot = dir / "frame.bmp";
        draws.exceptions(std::ios::badbit | std::ios::failbit);
        draws.open(dir / "draws.txt");
        draws << std::format("xfb {} width {} height {}\n",limit,renderer.Width(),renderer.Height());
        callbacks.observeDraw = [&](const key::gx::Display& display, unsigned primitive, auto vertices, unsigned coords) {
            if (frames + 1 != limit) return;
            key::gx::audit::WriteDraw(draws,++packetIndex,primitive,vertices,coords,renderer.Width(),renderer.Height());
            draws << display.DescribeState();
        };
    }
    if (!limit || trace) callbacks.motion = [&](auto vertices) {
        if (options.engineTrace || geometry) return trace->Vertices(vertices);
        return std::span<const key::gx::MotionVertex>{};
    };
    if (!options.syncCopies) {
        callbacks.defer = [&](uint32_t at, uint32_t size, bool xfb, key::gx::Display::Writeback produce) {
            if (xfb && frames + 1 == limit) return false; // Final BMP needs CPU pixels.
            DeferRamWrite(at, size, std::move(produce), xfb);
            if (!xfb) ++textureCopies;
            return true;
        };
    }
    key::gx::Display display(renderer, std::move(callbacks));
    key::gx::audit::Fifo audit(diagnostics.audit);
    key::gx::CommandProcessor cp(read, [&](auto packet, const auto& vat) {
        try {
            if ((options.engineTrace || geometry) && packet[0] >= 0x80)
                trace->Draw(cp.Stream().FifoOffset(),packet,vat);
            if (options.gxAudit) audit.Submit(packet,vat);
            if (!options.frameLog || packet[0] != 0x61 || packet[1] != 0x52)
                return display.Submit(packet, vat);
            const auto previous = frames;
            const auto start = FrameLog::Clock::now();
            display.Submit(packet, vat);
            auto& duration = frames == previous ? log.textureUs : log.displayUs;
            duration += std::chrono::duration_cast<std::chrono::microseconds>(FrameLog::Clock::now()-start).count();
            if (frames != previous) log.Record(frames, textureCopies, cp.Stats(), renderer.Stats());
        } catch (const std::exception&) {
            diagnostics.report.CapturePacket(packet, vat);
            throw;
        }
    });
    GraphicsFifo().Reset();
    GraphicsFifo().Configure(PhysicalRam, [&](auto burst) {
        const auto previous = frames;
        diagnostics.report.RecordBurst(burst);
        if (options.gxProfile) log.BeginBurst();
        try { cp.Feed(burst); }
        catch (const std::exception& e) {
            // Capture before a nested guest call or a Fiber unwind restores the caller.
            if (const auto* active = TryGetCpuContext())
                diagnostics.report.CaptureCpu(*active, RecompMod::g_currentTranslatedExecutionAddress);
            throw std::runtime_error(std::format("XFB #{} FIFO burst #{}: {}", frames + 1,
                                     GraphicsFifo().ConsumedBursts() + 1, e.what()));
        }
        if (options.gxProfile) log.EndBurst(FrameLog::Clock::now());
        if (limit && frames >= limit) throw Stop{};
        // A scene can contain more than 10,000 bursts per frame.
        if (window.hwnd && (previous != frames || (GraphicsFifo().ConsumedBursts() & 127) == 0)) {
            if (!window.Pump()) throw Stop{};
            if (previous != frames) {
                updateMotion(window.Frame(renderer, audio, active));
                rk5e01::ultrawide.scale = window.horizontalScale;
            }
        }
    });
    cpu.lr = 0xFFFFFFFF;
    cpu.pc = layout.entry;
    std::cout << "[key] RK5E01 Rev 0 __start 0x" << std::hex << cpu.pc << std::dec << std::endl;
    try {
        InvokeIndirectCpu(cpu.pc, &cpu);
        throw std::runtime_error("Unexpected return from __start");
    } catch (const Stop&) {
        const auto stats = renderer.Stats();
        if (stats.dlssFrames > stats.dlaaFrames || (initial != DlssMode::Off && initial != DlssMode::Dlaa))
            std::cout << "[key] DLSS frames=" << stats.dlssFrames - stats.dlaaFrames << '\n';
        if (stats.dlaaFrames || initial == DlssMode::Dlaa)
            std::cout << "[key] DLAA frames=" << stats.dlaaFrames << '\n';
        std::cout << std::format("[key] XFB copies={} texture copies={} draws={} vertices={} disc reads={} bytes={}\n",
            frames, textureCopies, cp.Stats().draws, cp.Stats().vertices, Ios().Disc()->ReadCount(), Ios().Disc()->BytesRead());
    } catch (const std::exception&) {
        try { diagnostics.lastFrame = display.TakeLastFrame(); } catch (...) {}
        diagnostics.width = renderer.Width();
        diagnostics.height = renderer.Height();
        try {
            const auto& fifo = GraphicsFifo();
            diagnostics.gx = std::format("\n[GX]\ncompleted_xfb={} texture_copies={} draws={} vertices={} "
                "packets={} pending_bytes={} display_lists={}\nFIFO base={:08X} end={:08X} distance={} control={:04X}\n",
                frames,textureCopies,cp.Stats().draws,cp.Stats().vertices,cp.Stream().Packets(),
                cp.Stream().PendingBytes(),cp.Stream().DisplayLists(),fifo.Base(),fifo.End(),fifo.Distance(),fifo.Control());
            diagnostics.gx += display.DescribeState();
        } catch (...) {} // Preserve the fault even if formatting runs out of memory.
        throw;
    }
}
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--stage" && std::string_view(argv[2]) == "list") {
        stage::List();
        return 0;
    }
    Options options;
    auto& launch = stage::Current();
    std::optional<unsigned> stageId;
    std::optional<stage::Position> start;
    const auto has = [&](std::string_view flag) { return std::find(argv + 1, argv + argc, flag) != argv + argc; };
    if (!has("--frames")) {
        options.config = has("--test-profile") ? "local/test-profile/settings.json" : "local/settings.json";
        try {
            options.disk = active = LoadSettings(options.config);
        } catch (const std::exception& e) {
            options.loadError = true;
            std::cerr << "[key] Cannot load " << options.config << ", using defaults: " << e.what() << '\n';
        }
    }
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto& motion = active.motion;
        if (arg == "--invert-tilt") { motion.invertTilt = true; continue; }
        if (arg == "--invert-x") { motion.invertX = true; continue; }
        if (arg == "--invert-y") { motion.invertY = true; continue; }
        if (i + 1 < argc && MotionOption(motion, arg, argv[i+1])) { ++i; continue; }
        if (arg == "--mute") { options.mute = true; continue; }
        if (arg == "--ultrawide") { active.ultrawide = true; continue; }
        if (arg == "--dlss" || arg == "--dlaa") {
            const auto mode = arg == "--dlaa" ? DlssMode::Dlaa : DlssMode::Quality;
            if (options.dlss != DlssMode::Off && options.dlss != mode) {
                std::cerr << "Choose either --dlss or --dlaa\n";
                return 2;
            }
            options.dlss = mode;
            continue;
        }
        if (arg == "--geometry-motion") { options.geometryMotion = true; continue; }
        if (arg == "--motion-debug") { options.motionDebug = true; continue; }
        if (arg == "--test-profile") { options.testProfile = true; continue; }
        if (arg == "--no-vsync") { options.vsync = false; continue; }
        if (arg == "--sync-copies") { options.syncCopies = true; continue; }
        if (arg == "--gx-profile") { options.gxProfile = options.frameLog = true; continue; }
        if (arg == "--engine-trace") { options.engineTrace = true; continue; }
        if (arg == "--gx-audit") { options.gxAudit = true; continue; }
        if (arg == "--gx-probe") { options.gxProbe = true; continue; }
        if (arg == "--frame-log") { options.frameLog = true; continue; }
        if (arg == "--stage" && !stageId && i + 1 < argc) {
            stageId = stage::ParseId(argv[++i]);
            if (stageId) continue;
        }
        if (arg == "--stage-pos" && !start && i + 2 < argc) {
            start = stage::ParsePosition(argv[i+1],argv[i+2]);
            i += 2;
            if (start) continue;
        }
        if (arg == "--frames" && !options.frames && i + 1 < argc) {
            const auto* begin = argv[++i];
            const auto* end = begin + std::strlen(begin);
            const auto result = std::from_chars(begin, end, options.frames);
            if (result.ec == std::errc{} && result.ptr == end && options.frames) continue;
        }
        std::cerr << "Usage: key_recomp --stage list\n"
                     "  key_recomp [--stage 0..42 [--stage-pos X Y]] [--test-profile] [--frames count [--gx-probe]]\n"
                     "  [--mute] [--no-vsync] [(--dlss | --dlaa) [--geometry-motion] | --motion-debug] [--engine-trace]\n"
                     "  [--ultrawide] [--frame-log] [--gx-profile] [--gx-audit] [--sync-copies]\n"
                     "  [--tilt auto|sensor|triggers|right_stick_y|right_stick_x|shoulders|keyboard|disabled]\n"
                     "  [--cursor auto|mouse|gyro|right_stick|disabled] [--invert-tilt] [--invert-x] [--invert-y]\n"
                     "  [--tilt-gain 0.25..3] [--cursor-speed 0.1..5] [--stick-deadzone 0..0.9] [--gyro-deadzone 0..0.1]\n";
        return 2;
    }
    const bool reconstruction = options.dlss != DlssMode::Off;
    if ((options.geometryMotion && !reconstruction) || (options.motionDebug && reconstruction)) {
        std::cerr << "Use --geometry-motion with --dlss or --dlaa, or use --motion-debug separately\n";
        return 2;
    }
    if (reconstruction && options.frames) {
        std::cerr << "--dlss and --dlaa require window presentation and cannot be combined with --frames\n";
        return 2;
    }
    if ((start && !stageId) || (options.gxProbe && !options.frames)) {
        std::cerr << "--stage-pos requires --stage and --gx-probe requires --frames\n";
        return 2;
    }
    if (reconstruction) {
        active.dlss = options.dlss;
        active.geometryMotion = options.geometryMotion;
    }
    if (stageId) launch.emplace(*stageId,start);
    auto& cpu = GetPersistentCpuContext();
    Diagnostics diagnostics;
    int result = 0;
    try {
        Run(cpu, options, diagnostics);
        if (launch && !launch->Loaded()) {
            std::cerr << "[stage] Stopped before the requested stage loaded\n";
            result = 1;
        }
    } catch (const std::exception& error) {
        std::cerr << "[key] " << error.what() << '\n'
                  << std::format("pc={:08X} lr={:08X} r1={:08X} r2={:08X} r13={:08X}\n",
                                 cpu.pc, cpu.lr, cpu.gpr[1], cpu.gpr[2], cpu.gpr[13]);
        diagnostics.Save(cpu,options,error.what());
        result = 1;
    }
    if (options.gxAudit) {
        try {
            diagnostics.audit.Write("captures/gx-live.md");
            std::cout << "[key] GX audit: captures/gx-live.md\n";
        } catch (const std::exception& e) {
            std::cerr << "[key] Cannot write GX audit: " << e.what() << '\n';
            result = 1;
        }
    }
    std::cout << std::format("[key] DSP init={} IOS callbacks={} IRQ={} switches={} FIFO bursts={}\n",
        Interrupts().Dsp().InitCount(), CompletedIosCallbacks(), DeliveredInterrupts(),
        ThreadStackSwitches(), GraphicsFifo().Bursts());
    audio.Report();
    GraphicsFifo().Reset();
    ShutdownThreadStacks();
    Memory::Reset();
    return result;
}
