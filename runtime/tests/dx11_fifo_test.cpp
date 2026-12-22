// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_capture.h"
#include "guest_abi/guest_abi.h"
#include "runtime/memory.h"
#include "gx/d3d11_renderer.h"
#include "gx/display.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
constexpr uint32_t Draw = 0x80000040, Flush = 0x80000060;
constexpr uint32_t PpcDraw = 0x80001000, PpcVertices = 0x80001100, PpcFlush = 0x80001200;

// Hand-written guest bodies use the same Win64 entry / SysV body contract
// as the translator. r3 holds the write pipe and r4 selects the failing frame.
MKW_TRANSLATED_ENTRY(SyntheticDraw)
MKW_DECLARE_TRANSLATED_BODY(SyntheticDraw) {
    PPC_WriteSpr(921, 0x0C008000);
    Memory::Write16(0xCC000024, 32);
    Memory::Write32(0xCC003010, 32);
    Memory::Write16(0xCC000002, 0x11);

    // A 64-byte ring and a separate list written through the cached alias.
    MemoryInline::FlatWriteRam32(0x80000080, 0x08500000);
    MemoryInline::FlatWriteRam32(0x80000084, 0x22000870);
    MemoryInline::FlatWriteRam32(0x80000088, 0x00016008);
    GX_HLE_FIFO_WriteCommand(0x40, 128, 32);
    const auto pipe = ctx->gpr[3];
    MemoryInline::FlatWrite8(pipe, 0x90);
    MemoryInline::FlatWrite16(pipe, 3);
    for (auto xy : {std::array{-0.8f,-0.8f}, std::array{0.8f,-0.8f}, std::array{0.f,0.8f}}) {
        MemoryInline::FlatWriteFloat32(pipe, xy[0]);
        MemoryInline::FlatWriteFloat32(pipe, xy[1]);
        MemoryInline::FlatWrite32(pipe, 0xFF4000FF);
    }
}

MKW_TRANSLATED_ENTRY(SyntheticFlush)
MKW_DECLARE_TRANSLATED_BODY(SyntheticFlush) {
    Memory::Write64(ctx->gpr[3], ctx->gpr[4] ? 0x6152000000000000ull : 0);
    Memory::Write64(ctx->gpr[3], 0);
}
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

constexpr unsigned width = 65, height = 63;

std::vector<uint8_t> ReplayCopies(key::gx::D3D11Renderer& renderer, bool deferred) {
    using namespace key::runtime;
    using namespace key::gx;
    Memory::Init(RamConfig(0, 2 * MemoryInline::kPageSize));
    EnableDolDataWrites(0x80000400);
    constexpr uint32_t xfb = Memory::kMem2PhysicalBase + 0x1000;
    constexpr uint32_t texture = xfb + 0x400;
    std::string events;
    Display::Callbacks callbacks{
        .copy = [&](const XfbCopy& copy, auto pixels) {
            Check(copy.address == xfb && copy.bytes == 512 && pixels.empty() == deferred, "XFB path");
            if (!deferred)
                std::ranges::copy(EncodeLinearXfb(copy, pixels), Memory::GetPointer(xfb, 512));
            events += 'X';
        },
        .token = [&](uint16_t token, bool irq) {
            Check(token == 0x1234 && irq, "Wrong copy token");
            events += 'T';
        },
        .finish = [&] { events += 'F'; },
        .textureDestination = [](uint32_t at, uint32_t bytes) -> std::span<uint8_t> {
            return {Memory::GetPointer(at, bytes), bytes};
        }
    };
    if (deferred) {
        callbacks.defer = [&](uint32_t at, uint32_t bytes, bool display, Display::Writeback produce) {
            Check(display ? at == xfb && bytes == 512 : at == texture && bytes == 1024, "Copy type");
            DeferRamWrite(at, bytes, std::move(produce), display);
            return true;
        };
    }
    Display display(renderer, std::move(callbacks));
    CommandProcessor cp({}, [&](auto packet, const auto& layout) { display.Submit(packet, layout); });
    auto bp = [&](uint8_t reg, uint32_t v) {
        cp.Feed(std::array<uint8_t,5>{0x61, reg, uint8_t(v>>16), uint8_t(v>>8), uint8_t(v)});
    };
    bp(0x4A, 0x3C0F); bp(0x4B, xfb >> 5); bp(0x4D, 1); bp(0x4E, 256);
    renderer.Clear({1,0,0,1});
    bp(0x52, 0x4003);
    // Replace red before any CPU read. Save green to texture and XFB, then clear blue.
    renderer.Clear({0,1,0,1});
    bp(0x4B, texture >> 5); bp(0x4D, 8); bp(0x52, 0x10063);
    bp(0x48, 0x1234);
    bp(0x4B, xfb >> 5); bp(0x4D, 1); bp(0x4F, 0xFF00); bp(0x50, 0xFF);
    bp(0x52, 0x4803); bp(0x45, 2);
    const auto clear = renderer.ReadRgba8();
    const auto frame = display.TakeLastFrame();
    Check(events == "XTXF" && clear.size() == 1024 && frame.size() == 1024 &&
          clear[2] == 255 && clear[1] == 0 && frame[1] == 255 && frame[2] == 0,
          "XFB, PE notifications or clear order");
    Check(!DeferredWriteStats().copies, "Snapshot materialized before RAM access");
    const auto* green = ResolveGuestRam(texture | 0x80000000, 1024);
    Check(green && green[0] == 255 && green[1] == 0 && green[32] == 255 && green[33] == 0 &&
          DeferredWriteStats().copies == (deferred ? 1 : 0), "Texture read forced unrelated XFB");
    const auto expected = EncodeLinearXfb({xfb,16,16,32,512}, frame);
    const auto* data = ResolveGuestRam(xfb | 0xC0000000, 2048);
    Check(data && std::ranges::equal(expected, std::span(data, 512)) &&
          DeferredWriteStats().copies == (deferred ? 2 : 0), "Stale XFB or redundant writeback");
    std::vector<uint8_t> result(data, data+2048);
    Memory::Reset();
    return result;
}

void DrawTranslated(CpuContext& cpu) {
    // Supply vertex input through the uncached alias. Generated lfs/lwz
    // instructions read it through the cached alias.
    constexpr float xy[]{-0.8f,-0.8f, 0.8f,-0.8f, 0.f,0.8f};
    for (unsigned i = 0; i < std::size(xy); ++i)
        Memory::WriteFloat32(0xC00000A0 + 4*i, xy[i]);
    Memory::Write32(0xC00000B8, 0xFF4000FF);
    cpu.gpr[1] = 0x800000E0;
    cpu.gpr[4] = 0x800000A0;
    cpu.lr = 0x800000FC;
    InvokeDirectCpu<PpcDraw>(&cpu);
    Check(cpu.lr == 0x800000FC && cpu.gpr[1] == 0x800000E0 && Memory::Read32(0xE4) == cpu.lr,
          "Translated call lost the link register or stack pointer");
    Check(cpu.gpr[3] == 0x18 && Memory::Read32(0xE8) == 0x18 && cpu.fpr[1].d == double(xy[5]),
          "Translated CP read, integer result or floating-point register differs");
    Check(Memory::Read32(0x84) == 0x22000870 && Memory::Read32(0xCC003014) == 32,
          "Translated display list or PI write pointer differs");
}

struct Frame {
    std::string capture;
    std::vector<uint8_t> pixels;
};

Frame Run(key::gx::D3D11Renderer& renderer, bool injectBp, bool save, bool translated) {
    const auto submit = [&](auto packet, const auto& layout) { renderer.Submit(packet, layout); };
    std::stringstream capture;
    Memory::Init(256);
    key::runtime::GxRecorder recorder(capture, key::runtime::ResolveGuestRam, submit);
    const auto& cp = recorder.Processor();
    auto& fifo = key::runtime::GraphicsFifo();
    fifo.Reset();
    fifo.Configure(key::runtime::ResolveGuestRam, [&](auto bytes) { recorder.Feed(bytes); });
    renderer.Clear({0,0,1,1});
    CpuContext cpu{};
    cpu.gpr[3] = 0xCC008000;
    if (translated) DrawTranslated(cpu);
    else InvokeDirectCpu<Draw>(&cpu);
    Check(fifo.ConsumedBursts() == 1 && cp.Stream().PendingBytes() == 23 && cp.Stats().draws == 0,
          "Draw must wait for the second burst");
    std::string failure;
    cpu.gpr[3] = 0xCC008000;
    cpu.gpr[4] = injectBp;
    try {
        InvokeIndirectCpu(translated ? PpcFlush : Flush, &cpu);
        recorder.Finish();
    } catch (const std::runtime_error& error) {
        if (!injectBp) throw;
        failure = error.what();
    }
    Check(!TryGetCpuContext() && !RecompMod::g_currentTranslatedExecutionAddress,
          "Guest context leaked after flush");
    // Two CP writes and 20 NOPs in the list, then the draw and optional BP.
    if (injectBp) {
        Check(failure == "GX burst #2: command #24 opcode 0x61: Unsupported KEYGX DX11 packet 0x61",
              "Unsupported BP was not captured at command #24");
        Check(fifo.ConsumedBursts() == 1 && cp.Stats().bp[0x52] == 0,
              "Failed BP or burst was counted as completed");
    } else {
        Check(fifo.ConsumedBursts() == 2 && cp.Stream().PendingBytes() == 0 && cp.Stats().bytes == 87,
              "Incomplete triangle capture");
        if (translated)
            Check((cpu.cr >> 28) == 2 && Memory::Read32(0xCC003014) == 0,
                  "Translated branch or FIFO wrap differs");
    }
    Check(cp.Stream().DisplayLists() == 1 && cp.Stats().cp[0x50] == 1 &&
          cp.Stats().draws == 1 && cp.Stats().vertices == 3,
          "Wrong packet boundaries or counters");
    fifo.Reset();
    Memory::Reset();
    auto pixels = renderer.ReadRgba8();
    const auto center = (width * (height/2) + width/2) * 4;
    constexpr uint8_t orange[]{255,64,0,255}, blue[]{0,0,255,255};
    Check(std::equal(orange,orange+4,pixels.begin()+center), "Triangle center color mismatch");
    Check(std::equal(blue,blue+4,pixels.begin()), "Clear color mismatch");

    if (save) {
        std::filesystem::create_directories("captures");
        std::ofstream file(injectBp ? "captures/bp.keyfifo" : "captures/triangle.keyfifo", std::ios::binary);
        file << capture.view();
        file.close();
        Check(bool(file), "Could not save synthetic capture");
    }
    renderer.Clear({0,0,1,1});
    std::string replayFailure;
    try {
        const auto stats = key::runtime::ReplayGxCapture(capture, submit);
        Check(stats.draws == 1 && stats.bytes == cp.Stats().bytes, "Replay counters differ");
    } catch (const std::runtime_error& error) {
        if (!injectBp) throw;
        replayFailure = error.what();
    }
    Check(replayFailure == failure, "Replay failed at a different command");
    Check(renderer.ReadRgba8() == pixels, "Replay differs from original frame");
    std::cout << (translated ? "Translated PPC: " : "Reference: ");
    if (injectBp) std::cout << "Reproduced " << failure << '\n';
    else std::cout << "2 bursts, 1 list, 1 triangle, 65x63 RGBA8 replay matched\n";
    return {std::move(capture).str(), std::move(pixels)};
}
}

int main(int argc, char** argv) {
    try {
        int arg = 1;
        const bool hardware = arg < argc && std::string_view(argv[arg]) == "--hardware";
        if (hardware) ++arg;
        key::gx::D3D11Renderer renderer(width, height, hardware ? key::gx::Adapter::Hardware : key::gx::Adapter::Warp);
        if (arg + 2 == argc && std::string_view(argv[arg]) == "--replay") {
            std::ifstream input(argv[arg+1], std::ios::binary);
            Check(bool(input), "Cannot open GX capture");
            renderer.Clear({0,0,1,1});
            const auto stats = key::runtime::ReplayGxCapture(input, [&](auto packet, const auto& layout) {
                renderer.Submit(packet, layout);
            });
            std::cout << "Replayed " << stats.bytes << " expanded bytes, " << stats.draws << " draws\n";
            return 0;
        }
        const bool save = arg + 1 == argc && std::string_view(argv[arg]) == "--capture";
        const bool compare = arg + 1 == argc && std::string_view(argv[arg]) == "--translated";
        Check(save || compare || arg == argc,
              "Usage: runtime_dx11_test [--hardware] [--capture | --replay FILE | --translated]");
        const BulkTranslatedFunctionRecord functions[]{
            {Draw, "draw", SyntheticDraw, FunctionKind::BaseTranslated, true, 0,
             0, 0, false, MKW_TRANSLATED_BODY_POINTER(SyntheticDraw)},
            {Flush, "flush", SyntheticFlush, FunctionKind::BaseTranslated, true, 0,
             0, 0, false, MKW_TRANSLATED_BODY_POINTER(SyntheticFlush)}
        };
        RegisterBulkTranslatedFunctions(functions, std::size(functions));
        TranslatedFunctionRegistry::Finalize();
        if (compare) {
            for (auto target : {PpcDraw, PpcVertices, PpcFlush})
                Check(TranslatedFunctionRegistry::FindRawByAddressPtr(target), "Missing translated registration");
        }
        for (bool injectBp : {false, true}) {
            const auto reference = Run(renderer, injectBp, save, false);
            if (compare) {
                const auto translated = Run(renderer, injectBp, false, true);
                Check(translated.capture == reference.capture, "Translated FIFO capture differs");
                Check(translated.pixels == reference.pixels, "Translated frame differs");
            }
        }
        if (compare) std::cout << "Translated PPC matched both reference captures and frames\n";
        if (!compare && !save && !hardware) {
            key::gx::D3D11Renderer small(16, 16, key::gx::Adapter::Warp);
            const auto sync = ReplayCopies(small, false);
            Check(ReplayCopies(small, true) == sync, "Snapshot and synchronous copy bytes differ");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
