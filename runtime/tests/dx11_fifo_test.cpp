// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_capture.h"
#include "guest_abi/gx_fifo.h"
#include "gx/d3d11_renderer.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
std::array<uint8_t, 256> ram{};
uint8_t* Resolve(uint32_t address, uint32_t size) {
    return uint64_t(address) + size <= ram.size() ? ram.data() + address : nullptr;
}
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

constexpr unsigned width = 65, height = 63;

void Run(key::gx::D3D11Renderer& renderer, bool injectBp, bool save) {
    const auto submit = [&](auto packet, const auto& layout) { renderer.Submit(packet, layout); };
    std::stringstream capture;
    key::runtime::GxRecorder recorder(capture, Resolve, submit);
    const auto& cp = recorder.Processor();
    auto& fifo = key::runtime::GraphicsFifo();
    fifo.Reset();
    fifo.SetWritePipeAddress(0x0C008000);
    fifo.Configure(Resolve, [&](auto bytes) { recorder.Feed(bytes); });
    // One 64-byte ring and a separate 32-byte display list containing VCD/VAT writes.
    fifo.Write16(0xCC000024, 32);
    fifo.Write32(0xCC003010, 32);
    fifo.Write16(0xCC000002, 0x11);
    constexpr uint8_t list[]{0x08,0x50,0,0,0x22,0, 0x08,0x70,0,1,0x60,8};
    std::copy(std::begin(list), std::end(list), ram.begin()+128);
    renderer.Clear({0,0,1,1});
    GX_HLE_FIFO_WriteCommand(0x40,128,32);
    GX_HLE_FIFO_Write8(0x90);
    GX_HLE_FIFO_Write16(3);
    for (auto xy : {std::array{-0.8f,-0.8f}, std::array{0.8f,-0.8f}, std::array{0.f,0.8f}}) {
        GX_HLE_FIFO_WriteFloat(xy[0]);
        GX_HLE_FIFO_WriteFloat(xy[1]);
        GX_HLE_FIFO_Write32(0xFF4000FF);
    }
    Check(fifo.ConsumedBursts() == 1 && cp.Stream().PendingBytes() == 23 && cp.Stats().draws == 0,
          "Draw must wait for the second burst");
    std::array<uint8_t,16> padding{};
    if (injectBp) padding = {0x61,0x52,0,0,0};
    std::string failure;
    try {
        GX_HLE_FIFO_WriteBurst(padding.data(), static_cast<uint32_t>(padding.size()));
        recorder.Finish();
    } catch (const std::runtime_error& error) {
        if (!injectBp) throw;
        failure = error.what();
    }
    // Two CP writes and 20 NOPs in the list, then the draw and optional BP.
    if (injectBp) {
        Check(failure == "GX burst #2: command #24 opcode 0x61: Unsupported KEYGX DX11 packet 0x61",
              "Unsupported BP was not captured at command #24");
        Check(fifo.ConsumedBursts() == 1 && cp.Stats().bp[0x52] == 0,
              "Failed BP or burst was counted as completed");
    } else {
        Check(fifo.ConsumedBursts() == 2 && cp.Stream().PendingBytes() == 0 && cp.Stats().bytes == 87,
              "Incomplete triangle capture");
    }
    Check(cp.Stream().DisplayLists() == 1 && cp.Stats().cp[0x50] == 1 &&
          cp.Stats().draws == 1 && cp.Stats().vertices == 3,
          "Wrong packet boundaries or counters");
    fifo.Reset();
    const auto pixels = renderer.ReadRgba8();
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
    ram.fill(0);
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
    if (injectBp) std::cout << "Reproduced " << failure << '\n';
    else std::cout << "2 bursts, 1 list, 1 triangle, 65x63 RGBA8 replay matched\n";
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
        Check(save || arg == argc, "Usage: runtime_dx11_test [--hardware] [--capture | --replay FILE]");
        Run(renderer, false, save);
        Run(renderer, true, save);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
