// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/boot_memory.h"
#include "runtime/memory.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

namespace {
using namespace key::runtime;

void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void Word(std::vector<uint8_t>& b, size_t p, uint32_t v) {
    for (unsigned i = 0; i != 4; ++i) b.at(p + i) = v >> (24 - 8 * i);
}

// RK5E01 address order differs from the DOL header order. Only the layout
// is reproduced here. All payloads are deterministic synthetic bytes.
struct Section {
    unsigned slot;
    uint32_t start, end;
};
constexpr Section Sections[] = {
    {0,  0x80004000, 0x80006720},
    {7,  0x80006720, 0x800067C0},
    {8,  0x800067C0, 0x80006880},
    {1,  0x80006880, 0x807E3420},
    {9,  0x807E3420, 0x807E37A0},
    {10, 0x807E37A0, 0x807E37C0},
    {11, 0x807E37C0, 0x808390A0},
    {12, 0x808390A0, 0x808DF3E0},
    {13, 0x808DF3E0, 0x808E4D00},
    {14, 0x808E68E0, 0x808EE220}, // _sdata2 lies inside the BSS envelope.
};

BootData Fixture() {
    BootData b;
    b.dol.resize(0x100);
    for (const auto& [slot, start, end] : Sections) {
        const uint32_t offset = b.dol.size();
        Word(b.dol, slot * 4, offset);
        Word(b.dol, 0x48 + slot * 4, start);
        Word(b.dol, 0x90 + slot * 4, end - start);
        b.dol.resize(offset + (end - start));
        for (uint32_t i = 0; i < end - start; ++i)
            b.dol[offset + i] = uint8_t(1 + (slot * 17 + i) % 255);
    }
    Word(b.dol, 0xD8, 0x808E4D00);
    Word(b.dol, 0xDC, 0x809D4278 - 0x808E4D00);
    Word(b.dol, 0xE0, 0x80004050);

    b.boot.resize(0x440);
    b.bi2.resize(0x2000);
    b.fst.resize(32);
    b.tmd.resize(0x1E4);
    const char id[] = "RK5E01";
    std::copy_n(id, 6, b.boot.begin());
    Word(b.boot, 0x18, 0x5D1C9EA3);
    Word(b.boot, 0x428, 8);
    Word(b.boot, 0x42C, 82312 / 4);
    Word(b.tmd, 0, 0x10001);
    Word(b.tmd, 0x184, 1);
    Word(b.tmd, 0x188, 56);
    Word(b.tmd, 0x18C, 0x10000);
    Word(b.tmd, 0x190, 0x524B3545);
    b.apploader.resize(48);
    Word(b.apploader, 16, 0x81200000);
    Word(b.apploader, 20, 16);
    // Synthetic initializer with a deliberately different minimum revision.
    Word(b.apploader, 32, 0x3C000038);
    Word(b.apploader, 36, 0x3C608000);
    Word(b.apploader, 40, 0x6000007B);
    Word(b.apploader, 44, 0x90033188);
    Word(b.fst, 0, 0x1000000);
    Word(b.fst, 8, 2);
    Word(b.fst, 12, 1);
    Word(b.fst, 16, 0x100);
    Word(b.fst, 20, 16);
    b.fst[25] = 'a';
    b.bi2[0x27] = 5;
    return b;
}

void CheckBytes(uint32_t address, std::span<const uint8_t> bytes) {
    Check(std::equal(bytes.begin(), bytes.end(), Memory::GetPointer(address, bytes.size())),
          "Loaded bytes differ from the synthetic input");
}

void CheckZero(uint32_t start, uint32_t end) {
    const auto* p = Memory::GetPointer(start, end - start);
    Check(std::all_of(p, p + (end - start), [](uint8_t v) { return v == 0; }),
          "Unexpected bytes in BSS gap or reserved stack");
}

void CheckLoad(const BootData& b) {
    const auto layout = InitializeBootMemory(b);
    Check(layout.entry == 0x80004050, "DOL entry");
    Check(!MemoryInline::g_fullWritablePageBias[0x807] && !MemoryInline::g_fullWritablePageBias[7] &&
          MemoryInline::g_fullWritablePageBias[0x808] && MemoryInline::g_fullWritablePageBias[0xD00],
          "DOL text page or MEM2 data bias");
    size_t offset = 0x100;
    for (const auto& section : Sections) {
        CheckBytes(section.start, std::span(b.dol).subspan(offset, section.end - section.start));
        offset += section.end - section.start;
    }
    CheckZero(0x808E4D00, 0x808E68E0);
    CheckZero(0x808EE220, 0x809E6298);
    Check(layout.titleId == 0x00010000524B3545ull, "IOS title identity from TMD");
    CheckBytes(0xC0000000, std::span(b.boot).first(32));
    Check(Memory::Read32(0x20) == 0x0D15EA5E && Memory::Read32(0x24) == 1 &&
          Memory::Read32(0x28) == 0x01800000 && Memory::Read32(0x2C) == 0x23, "Boot info");
    Check(!Memory::Read32(0x30) && !Memory::Read32(0x60) && !Memory::Read32(0x310C) &&
          !Memory::Read32(0x3FFC), "Arena low, debug hook and low memory must start clear");
    Check(Memory::Read32(0xF8) == 243000000 && Memory::Read32(0xFC) == 729000000, "Broadway clocks");
    Check(Memory::Read32(0x3100) == 0x01800000 && Memory::Read32(0x3108) == 0x81800000, "MEM1 bounds");
    Check(Memory::Read32(0x3118) == 0x04000000 && Memory::Read32(0x3124) == 0x90000800, "Retail MEM2");
    Check(Memory::Read32(0x3128) == 0x935E0000 && Memory::Read32(0x3130) == 0x935E0000 &&
          Memory::Read32(0x3134) == 0x93600000 && Memory::Read32(0x3148) == 0x93600000, "IOS56 IPC arena");
    Check(Memory::Read32(0x3140) == 0x0038161E && Memory::Read32(0x3188) == 0x0038007B,
          "IOS56 profile and apploader minimum must be distinct");
    Check(layout.arenaHi == layout.bi2 && layout.bi2 == 0x817E9E60 && layout.fst == 0x817EBE60,
          "Reserve aligned FST capacity, not just the 32 bytes used");
    Check(Memory::Read32(0x34) == layout.arenaHi && Memory::Read32(0x3110) == layout.arenaHi &&
          Memory::Read32(0xF4) == layout.bi2 && Memory::Read32(0x38) == layout.fst &&
          Memory::Read32(0x3C) == 82312, "Guest metadata pointers and capacity");
    CheckBytes(layout.bi2, b.bi2);
    CheckBytes(layout.fst, b.fst);

    for (auto base : {0u, 0x80000000u, 0xC0000000u})
        Check(Memory::Contains(base, 0x01800000) && !Memory::Contains(base + 0x01800000, 1), "MEM1 alias");
    for (auto base : {0x10000000u, 0x90000000u, 0xD0000000u})
        Check(Memory::Contains(base, 0x04000000) && !Memory::Contains(base + 0x04000000, 1), "MEM2 alias");
    Check(!Memory::Read32(0x90000000) && !Memory::Read32(0x93FFFFFC), "Fresh MEM2");
    Memory::Write32(0xD3FFFFFC, 0x12345678);
    Check(Memory::Read32(0x13FFFFFC) == 0x12345678 && Memory::Read32(0x93FFFFFC) == 0x12345678,
          "MEM2 aliases do not share storage");
}

void CheckRejected(const BootData& b) {
    const auto* before = Memory::GetPointer(0);
    const auto reject = [&](const BootData& bad, std::string_view diagnostic) {
        try { InitializeBootMemory(bad); }
        catch (const std::runtime_error& e) {
            if (std::string_view(e.what()).find(diagnostic) == std::string_view::npos) throw;
            Check(Memory::GetPointer(0) == before && Memory::Read32(0) == 0xCCCCCCCC &&
                  Memory::Read32(0x80004000) == 0xCCCCCCCC && Memory::Read32(0x93FFFFFC) == 0x12345678,
                  "Invalid input replaced or modified live RAM");
            return;
        }
        throw std::runtime_error("Accepted malformed boot image");
    };
    auto bad = b;
    // Restore only the changed field between cases, keeping the full DOL in place.
    const auto rejectWord = [&](std::vector<uint8_t>& bytes, size_t p, uint32_t value,
                                std::string_view diagnostic) {
        std::array<uint8_t, 4> original;
        std::copy_n(bytes.begin() + p, 4, original.begin());
        Word(bytes, p, value);
        reject(bad, diagnostic);
        std::ranges::copy(original, bytes.begin() + p);
    };

    rejectWord(bad.boot, 4, 0x30310001, "RK5E01");
    bad.bi2.pop_back();
    reject(bad, "BI2");
    bad.bi2 = b.bi2;
    rejectWord(bad.tmd, 0x188, 58, "TMD");
    rejectWord(bad.tmd, 0, 0x10000, "TMD");
    rejectWord(bad.tmd, 0x190, 0, "TMD");
    rejectWord(bad.apploader, 20, 0xFFFFFFFF, "apploader");
    rejectWord(bad.apploader, 16, 0x81200010, "apploader");
    rejectWord(bad.apploader, 16, 0x81200001, "apploader");
    rejectWord(bad.apploader, 44, 0x90033184, "IOS requirement");
    rejectWord(bad.apploader, 32, 0x3C000039, "IOS requirement");
    rejectWord(bad.apploader, 40, 0x6000161F, "IOS requirement");
    bad.apploader.insert(bad.apploader.end(), b.apploader.begin() + 32, b.apploader.end());
    Word(bad.apploader, 20, 32);
    reject(bad, "IOS requirement");
    bad.apploader.clear();
    reject(bad, "apploader");
    bad.apploader = b.apploader;

    rejectWord(bad.boot, 0x428, 9, "capacity");
    rejectWord(bad.boot, 0x42C, 7, "capacity");
    rejectWord(bad.boot, 0x42C, 0xFFFFFFFF, "capacity");
    rejectWord(bad.fst, 8, 0xFFFFFFFF, "node table");
    rejectWord(bad.fst, 12, 99, "name/type");
    rejectWord(bad.fst, 12, 0x01000001, "directory");
    std::fill(bad.fst.begin() + 25, bad.fst.end(), 'x');
    reject(bad, "name/type");
    bad.fst = b.fst;

    rejectWord(bad.dol, 0, 0xFC, "DOL file range");
    rejectWord(bad.dol, 4, 0xFFFFFFFC, "DOL file range");
    rejectWord(bad.dol, 4, 0x100, "Overlapping DOL file");
    rejectWord(bad.dol, 0x4C, 0x80004000, "Overlapping DOL destinations");
    rejectWord(bad.dol, 0xE0, 0x80004054, "DOL entry");
    rejectWord(bad.dol, 0x90, 0x50, "DOL entry");
    rejectWord(bad.dol, 0xDC, 0xFFFFFFFF, "BSS");
    rejectWord(bad.dol, 0xD8, 0x80003FFC, "BSS");
    for (auto address : {0x80003FFCu, 0x809D4278u, 0x809E6294u, 0x817E9E5Cu, 0x90000000u, 0xFFFFFFFCu})
        rejectWord(bad.dol, 0x48 + 14 * 4, address, "DOL destination");
    bad.dol.pop_back();
    reject(bad, "DOL file range");
    bad.dol.resize(0xFF);
    reject(bad, "DOL header");
}
}

int main() {
    try {
        const auto data = Fixture();
        CheckLoad(data);
        for (auto address : {0u, 0x60u, 0x3188u, 0x80004000u, 0x808E4D00u, 0x808E68E0u,
                             0x808EE220u, 0x809E4278u, 0x817E9E60u, 0x817EBE60u, 0x90000000u})
            Memory::Write32(address, 0xCCCCCCCC);
        CheckRejected(data);
        Memory::Reset();
        Check(!Memory::Contains(0, 1) && !Memory::Contains(0x90000000, 1), "Reset retained RAM");
        CheckLoad(data);
        Memory::Reset();
        std::cout << "Boot memory and reload checks passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
