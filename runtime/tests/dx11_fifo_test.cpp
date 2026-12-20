// SPDX-License-Identifier: GPL-3.0-only
#include "KEYRuntime/gx_fifo.h"
#include "guest_abi/gx_fifo.h"
#include "KEYGX/d3d11_renderer.h"
#include <algorithm>
#include <iostream>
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

void Run(KEYGX::Adapter adapter) {
    constexpr unsigned width = 65, height = 63;
    KEYGX::D3D11Renderer renderer(width, height, adapter);
    const auto submit = [&](auto packet, const auto& layout) { renderer.Submit(packet, layout); };
    std::vector<uint8_t> capture;
    KEYGX::CommandProcessor cp([](uint32_t address, uint32_t size) -> std::span<const uint8_t> {
        if (auto* data = Resolve(address, size)) return {data,size};
        return {};
    }, [&](auto packet, const auto& layout) {
        submit(packet, layout);
        capture.insert(capture.end(), packet.begin(), packet.end());
    });
    auto& fifo = KEYRuntime::GraphicsFifo();
    fifo.Reset();
    fifo.SetWritePipeAddress(0x0C008000);
    fifo.Configure(Resolve, [&](auto bytes) { cp.Feed(bytes); });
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
    const std::array<uint8_t,16> padding{};
    GX_HLE_FIFO_WriteBurst(padding.data(), static_cast<uint32_t>(padding.size()));
    Check(fifo.ConsumedBursts() == 2 && cp.Stream().PendingBytes() == 0 &&
          cp.Stream().DisplayLists() == 1 && cp.Stats().cp[0x50] == 1 &&
          cp.Stats().draws == 1 && cp.Stats().vertices == 3 && cp.Stats().bytes == 87,
          "Wrong packet boundaries or counters");
    fifo.Reset();
    const auto pixels = renderer.ReadRgba8();
    const auto center = (width * (height/2) + width/2) * 4;
    constexpr uint8_t orange[]{255,64,0,255}, blue[]{0,0,255,255};
    Check(std::equal(orange,orange+4,pixels.begin()+center), "Triangle center color mismatch");
    Check(std::equal(blue,blue+4,pixels.begin()), "Clear color mismatch");

    // Replay expanded packets without a runtime, guest RAM or the original chunk boundaries.
    ram.fill(0);
    renderer.Clear({0,0,1,1});
    KEYGX::CommandProcessor replay({}, submit);
    for (auto byte : capture) replay.Feed({&byte,1});
    Check(replay.Stream().PendingBytes() == 0 && replay.Stats().draws == 1 &&
          renderer.ReadRgba8() == pixels, "Expanded replay differs from original frame");
    bool rejected = false;
    try {
        constexpr uint8_t bp[]{0x61,0x52,0,0,0};
        replay.Feed(bp);
    } catch (const std::runtime_error&) { rejected = true; }
    Check(rejected, "Unsupported BP command was silently accepted");
    std::cout << "2 bursts, 1 list, 1 triangle, 65x63 RGBA8 replay matched\n";
}
}

int main(int argc, char** argv) {
    try {
        bool hardware = argc == 2 && std::string_view(argv[1]) == "--hardware";
        Run(hardware ? KEYGX::Adapter::Hardware : KEYGX::Adapter::Warp);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
