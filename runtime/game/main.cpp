// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "audio_output.h"
#include "input/gamepad.h"
#include "gx/display.h"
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
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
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
namespace fs = std::filesystem;
std::array<uint8_t, 128> dspInit;
std::array<uint8_t, 8192> axCode;
AxMailbox ax;
AudioOutput audio;
GamepadInput gamepad;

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

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE)) {
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_KILLFOCUS || msg == WM_SETFOCUS) WpadFocus(msg == WM_SETFOCUS);
    if (msg == WM_MOUSELEAVE || msg == WM_SIZE) WpadMouse({}, false);
    if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        RECT rect{};
        GetClientRect(window, &rect);
        const POINT point{short(LOWORD(lp)), short(HIWORD(lp))};
        // DXGI stretches the rendered image over the full client area.
        if (PtInRect(&rect, point) && rect.right > 1 && rect.bottom > 1)
            WpadMouse(Pointer{2.f * point.x / (rect.right - 1) - 1, 2.f * point.y / (rect.bottom - 1) - 1},
                      (wp & MK_LBUTTON) != 0);
        else WpadMouse({}, false);
        return 0;
    }
    if (msg == WM_KEYDOWN || msg == WM_KEYUP) {
        if (msg == WM_KEYUP || !(lp & (1u << 30))) WpadKey(uint32_t(wp), msg == WM_KEYDOWN);
        return 0;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

struct Window {
    HWND hwnd{};
    void Open() {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"KEY-Recomp";
        if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register game window");
        RECT rect{0, 0, 960, 540};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd = CreateWindowW(wc.lpszClassName, L"KEY-Recomp | RK5E01", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, rect.right-rect.left, rect.bottom-rect.top,
                             nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd) throw std::runtime_error("Cannot open game window");
        ShowWindow(hwnd, SW_SHOW);
    }
    void Pump() {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) throw Stop{};
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    ~Window() { if (hwnd) DestroyWindow(hwnd); }
};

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
    MotionSettings motion;
    unsigned frames = 0;
    bool mute = false;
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
    if (name == "--tilt")
        return source(settings.tilt, std::array{"auto","sensor","triggers","right_stick_y","right_stick_x",
                                               "shoulders","keyboard","disabled"});
    if (name == "--cursor")
        return source(settings.pointer, std::array{"auto","mouse","gyro","right_stick","disabled"});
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
    key::gx::RendererStats renderer{};
    uint64_t lastReads = 0;
    bool detailed = false;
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
                ",writebacks,writeback_us";
        if (detailed) file << ",gx_us,max_burst_us,max_gap_us";
        file << '\n';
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
        if (frames > 1) {
            file << frames << ',' << std::chrono::duration_cast<std::chrono::microseconds>(now-last).count()
                 << ',' << displayUs << ',' << textureUs << ',' << textures-lastTextures
                 << ',' << stats.draws-lastDraws << ',' << stats.vertices-lastVertices
                 << ',' << bursts-lastBursts << ',' << idle.totalNs/1000 << ',' << idle.longestNs/1000
                 << ',' << reads-lastReads << ',' << matrix.fast-matrices.fast << ',' << matrix.fallback-matrices.fallback
                 << ',' << gpu.draws-renderer.draws << ',' << gpu.uploads-renderer.uploads
                 << ',' << gpu.uploadBytes-renderer.uploadBytes << ',' << writes.copies-writebacks.copies
                 << ',' << (writes.elapsedNs-writebacks.elapsedNs)/1000;
            if (detailed) {
                const auto us = [](auto d) { return std::chrono::duration_cast<std::chrono::microseconds>(d).count(); };
                file << ',' << us(gx) << ',' << us(longestBurst) << ',' << us(longestGap);
            }
            file << '\n';
        }
        if (detailed) {
            gx = longestBurst = longestGap = {};
            boundary = Clock::now(); // Exclude logging itself from GX time.
        }
        lastReads = reads;
        matrices = matrix;
        writebacks = writes;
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
    TranslatedFunctionRegistry::Finalize();
    ResetCpu();
    const auto layout = Load(root);
    InitDevices(root, options.testProfile ? "local/test-profile/RK5E01" : "saves/RK5E01", layout);
    const GamepadReader poll = [] { return gamepad.Read(); };
    ResetWpad(true, options.motion, limit ? nullptr : poll);
    Window window;
    key::gx::D3D11Renderer renderer(640, 480);
    if (!limit) {
        gamepad.Open();
        window.Open();
        renderer.AttachWindow(window.hwnd, options.vsync);
        if (!options.mute) audio.Open();
    }
    FrameLog log;
    if (options.frameLog) log.Open(options.gxProfile);
    unsigned frames = 0, textureCopies = 0;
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
            if (frames == limit) SaveFrame("captures/boot.bmp",copy.width,copy.height,rgba);
        },
        .token = [](uint16_t token, bool irq) { Pixels().SetToken(token, irq); },
        .finish = [] { Pixels().Finish(); },
        .textureDestination = [&](uint32_t at, uint32_t length) -> std::span<uint8_t> {
            auto* p = PhysicalRam(at, length);
            if (!p) return {};
            ++textureCopies;
            return {p, length};
        },
        .arrayView = GuestRamPage
    };
    if (!options.syncCopies) {
        callbacks.defer = [&](uint32_t at, uint32_t size, bool xfb, key::gx::Display::Writeback produce) {
            if (xfb && frames + 1 == limit) return false; // Final BMP needs CPU pixels.
            DeferRamWrite(at, size, std::move(produce));
            if (!xfb) ++textureCopies;
            return true;
        };
    }
    key::gx::Display display(renderer, std::move(callbacks));
    key::gx::CommandProcessor cp(read, [&](auto packet, const auto& vat) {
        try {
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
        if (window.hwnd && (previous != frames || (GraphicsFifo().ConsumedBursts() & 127) == 0))
            window.Pump();
    });
    cpu.lr = 0xFFFFFFFF;
    cpu.pc = layout.entry;
    std::cout << "[key] RK5E01 Rev 0 __start 0x" << std::hex << cpu.pc << std::dec << std::endl;
    try {
        InvokeIndirectCpu(cpu.pc, &cpu);
        throw std::runtime_error("Unexpected return from __start");
    } catch (const Stop&) {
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
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto& motion = options.motion;
        if (arg == "--invert-tilt") { motion.invertTilt = true; continue; }
        if (arg == "--invert-x") { motion.invertX = true; continue; }
        if (arg == "--invert-y") { motion.invertY = true; continue; }
        if (i + 1 < argc && MotionOption(motion, arg, argv[i+1])) { ++i; continue; }
        if (arg == "--mute") { options.mute = true; continue; }
        if (arg == "--test-profile") { options.testProfile = true; continue; }
        if (arg == "--no-vsync") { options.vsync = false; continue; }
        if (arg == "--sync-copies") { options.syncCopies = true; continue; }
        if (arg == "--gx-profile") { options.gxProfile = options.frameLog = true; continue; }
        if (arg == "--frame-log") { options.frameLog = true; continue; }
        if (arg == "--frames" && !options.frames && i + 1 < argc) {
            const auto* begin = argv[++i];
            const auto* end = begin + std::strlen(begin);
            const auto result = std::from_chars(begin, end, options.frames);
            if (result.ec == std::errc{} && result.ptr == end && options.frames) continue;
        }
        std::cerr << "Usage: key_recomp [--test-profile] [--frames count] [--mute] [--no-vsync] [--frame-log] [--gx-profile] [--sync-copies]\n"
                     "  [--tilt auto|sensor|triggers|right_stick_y|right_stick_x|shoulders|keyboard|disabled]\n"
                     "  [--cursor auto|mouse|gyro|right_stick|disabled] [--invert-tilt] [--invert-x] [--invert-y]\n"
                     "  [--tilt-gain 0.25..3] [--cursor-speed 0.1..5] [--stick-deadzone 0..0.9] [--gyro-deadzone 0..0.1]\n";
        return 2;
    }
    auto& cpu = GetPersistentCpuContext();
    Diagnostics diagnostics;
    int result = 0;
    try {
        Run(cpu, options, diagnostics);
    } catch (const std::exception& error) {
        std::cerr << "[key] " << error.what() << '\n'
                  << std::format("pc={:08X} lr={:08X} r1={:08X} r2={:08X} r13={:08X}\n",
                                 cpu.pc, cpu.lr, cpu.gpr[1], cpu.gpr[2], cpu.gpr[13]);
        diagnostics.Save(cpu,options,error.what());
        result = 1;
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
