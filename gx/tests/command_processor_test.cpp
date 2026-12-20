// SPDX-License-Identifier: GPL-3.0-only
#include "KEYGX/command_processor.h"
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
}
int main() {
    try {
        using KEYGX::VertexLayout;
        Check(VertexLayout{0x2200,0,0x16008}.Stride() == 12, "XY/F32 + RGBA8");
        Check(VertexLayout{0x1FF}.Stride() == 9, "Matrix index flags");
        Check(VertexLayout{0x1800,0,0x80000200}.Stride() == 6, "Three normal indices");
        Check(VertexLayout{0x1800,0,0x200}.Stride() == 2, "Single indexed NBT");
        Check(VertexLayout{0x800,0,0x1200}.Stride() == 36, "Direct NBT/F32");
        Check(VertexLayout{0,0x5555,9<<21,9u<<27,9u<<23}.Stride() == 29, "VAT A/B/C texture fields");
        Check(VertexLayout{0x600,0xAAAA}.Stride() == 10, "Indexed POS16 + eight TEX8");
        bool rejected = false;
        try { VertexLayout{0x200,0,0xF}.Stride(); }
        catch (const std::runtime_error&) { rejected = true; }
        Check(rejected, "Unknown direct type accepted");

        KEYGX::CommandProcessor cp({}, [](auto, const auto&) {});
        constexpr uint8_t data[]{
            0x61,0x52,0,0,0, 0x10,0,0,0,0, 1,2,3,4, 0x20,0,0,0,0,
            8,0x50,0,0,2,0, 8,0x74,0,0,0,8, 0x94,0,1, 0,0,0,0,0,0,0,0,
            8,0x50,0,0,4,0, 0x94,0,1,0x80
        };
        cp.Feed(data);
        const auto& stats = cp.Stats();
        Check(stats.bp[0x52] == 1 && stats.xfWords == 1 && stats.indexedLoads == 1, "State counts");
        Check(stats.cp[0x50] == 2 && stats.opcode[0x94] == 2 && stats.vat[4] == 2 &&
              stats.vertices == 2 && stats.bytes == sizeof(data) && !cp.Stream().PendingBytes(), "VAT change");
        std::cout << "KEYGX vertex layout and packet counters passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
