// SPDX-License-Identifier: GPL-3.0-only
// Adapted from kirby-epic-yarn-recomp. See runtime/NOTICE for IOS56 and SDK sources.
#include "runtime/boot_memory.h"
#include "runtime/memory.h"
#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>

namespace key::runtime {
namespace {
constexpr uint32_t Mem1End = Memory::kMem1CachedBase + Memory::kMem1Size;
constexpr uint32_t Mem2Size = 0x04000000;
constexpr uint32_t IosVersion = 0x0038161E;
// RK5E01 Rev 0 reserves the initial 64 KiB stack and SDK debug stack above BSS.
constexpr uint32_t StackBottom = 0x809D4278;
constexpr uint32_t ProtectedEnd = 0x809E4278 + 0x2020;

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

uint32_t Word(std::span<const uint8_t> b, size_t p) {
    Require(p <= b.size() && b.size() - p >= 4, "Truncated boot metadata word");
    return (uint32_t(b[p]) << 24) | (uint32_t(b[p + 1]) << 16) | (uint32_t(b[p + 2]) << 8) | b[p + 3];
}

struct DolSection {
    uint32_t offset, address, size;
};

struct DolLayout {
    std::vector<DolSection> sections;
    uint32_t textEnd{};
};

DolLayout ValidateDol(std::span<const uint8_t> dol, uint32_t bi2) {
    Require(dol.size() >= 0x100, "Truncated DOL header");
    const auto inProgram = [bi2](uint32_t address, uint32_t size) {
        const auto end = uint64_t(address) + size;
        return address >= 0x80004000 && end <= bi2 &&
               (end <= StackBottom || address >= ProtectedEnd);
    };
    const auto bssSize = Word(dol, 0xDC);
    Require(!bssSize || inProgram(Word(dol, 0xD8), bssSize), "Invalid DOL BSS range");

    const auto entry = Word(dol, 0xE0);
    bool executable = false;
    DolLayout layout;
    // Each header array has seven text slots followed by eleven data slots.
    for (unsigned i = 0; i < 18; ++i) {
        const auto size = Word(dol, 0x90 + i * 4);
        if (!size) continue;
        const auto offset = Word(dol, i * 4);
        const auto address = Word(dol, 0x48 + i * 4);
        Require(offset >= 0x100 && uint64_t(offset) + size <= dol.size(), "Invalid DOL file range");
        Require(inProgram(address, size), "Invalid DOL destination");
        for (const auto& other : layout.sections) {
            Require(uint64_t(offset) + size <= other.offset || uint64_t(other.offset) + other.size <= offset,
                    "Overlapping DOL file ranges");
            Require(address + size <= other.address || other.address + other.size <= address,
                    "Overlapping DOL destinations");
        }
        if (i < 7) {
            layout.textEnd = std::max(layout.textEnd, address + size);
            if (address <= entry && uint64_t(entry) + 4 <= address + size) executable = true;
        }
        layout.sections.push_back({offset, address, size});
    }
    Require(entry == 0x80004050 && executable, "Invalid RK5E01 DOL entry");
    return layout;
}

void ValidateFst(const std::vector<uint8_t>& fst) {
    Require(fst.size() >= 12 && Word(fst, 0) == 0x01000000 && Word(fst, 4) == 0,
            "Invalid FST root");
    const uint32_t count = Word(fst, 8);
    Require(count && uint64_t(count) * 12 < fst.size(), "FST node table exceeds file");
    const size_t strings = size_t(count) * 12;
    // All names share the string table. Find the last terminator once.
    const auto stringsEnd = std::find(fst.rbegin(), fst.rend(), 0).base();
    std::vector<std::pair<uint32_t, uint32_t>> directories{{0, count}};
    for (uint32_t i = 1; i < count; ++i) {
        while (i == directories.back().second) directories.pop_back();
        const uint32_t name = Word(fst, i * 12), type = name >> 24;
        const size_t start = strings + (name & 0xFFFFFF);
        Require(type <= 1 && start < size_t(stringsEnd - fst.begin()), "Invalid FST name/type");
        if (type) {
            const uint32_t parent = Word(fst, i * 12 + 4), end = Word(fst, i * 12 + 8);
            Require(parent == directories.back().first && end > i && end <= directories.back().second,
                    "Invalid FST directory bounds");
            directories.emplace_back(i, end);
        }
    }
}

uint32_t MinimumIos(const BootData& b) {
    // The supported disc uses an RSA-2048 TMD header. This checks format and
    // compatibility, not cryptographic authenticity. No ticket keys are read.
    Require(b.tmd.size() >= 0x1E4 && b.tmd.size() <= 0x100000 && Word(b.tmd, 0) == 0x10001 &&
            Word(b.tmd, 0x184) == 1 && Word(b.tmd, 0x188) == 56 &&
            Word(b.tmd, 0x18C) == 0x10000 && Word(b.tmd, 0x190) == 0x524B3545,
            "TMD must request IOS56 for RK5E");
    // The apploader supplies MINIMUM_IOS_VERSION, which OSInit compares with
    // IOS_VERSION before continuing. Read its actual initialization sequence;
    // do not weaken the game's check or infer a minimum revision from the TMD.
    Require(b.apploader.size() >= 32 && b.apploader.size() <= 0x100000, "Invalid apploader size");
    const auto codeSize = Word(b.apploader, 20), trailerSize = Word(b.apploader, 24);
    const auto entry = Word(b.apploader, 16);
    Require(!(codeSize & 3) && !(entry & 3) && uint64_t(codeSize) + trailerSize + 32 == b.apploader.size() &&
            entry >= 0x81200000 && uint64_t(entry) < 0x81200000ull + codeSize,
            "Invalid apploader section sizes or entry");
    uint32_t minimumIos = 0, matches = 0;
    for (uint32_t offset = 32; uint64_t(offset) + 16 <= uint64_t(codeSize) + 32; offset += 4) {
        const auto upper = Word(b.apploader, offset), lower = Word(b.apploader, offset + 8);
        // lis r0,hi; lis r3,0x8000; ori r0,r0,lo; stw r0,0x3188(r3).
        if ((upper & 0xFFFF0000) == 0x3C000000 && Word(b.apploader, offset + 4) == 0x3C608000 &&
            (lower & 0xFFFF0000) == 0x60000000 && Word(b.apploader, offset + 12) == 0x90033188) {
            minimumIos = ((upper & 0xFFFF) << 16) | (lower & 0xFFFF);
            ++matches;
        }
    }
    Require(matches == 1 && (minimumIos >> 16) == Word(b.tmd, 0x188) && minimumIos <= IosVersion,
            "Apploader IOS requirement is missing, ambiguous or unsupported by the IOS56 profile");
    return minimumIos;
}

void Copy(uint32_t address, std::span<const uint8_t> bytes) {
    std::ranges::copy(bytes, Memory::GetPointer(address, bytes.size()));
}
}

BootLayout InitializeBootMemory(const BootData& b) {
    Require(b.boot.size() == 0x440 && std::equal(b.boot.begin(), b.boot.begin() + 6, "RK5E01") &&
            b.boot[6] == 0 && b.boot[7] == 0 && Word(b.boot, 0x18) == 0x5D1C9EA3,
            "Boot metadata is not Wii RK5E01 Rev 0, disc 0");
    Require(b.bi2.size() == 0x2000, "BI2 must contain exactly 8192 bytes");
    const auto minimumIos = MinimumIos(b);
    const uint64_t fstSize = uint64_t(Word(b.boot, 0x428)) * 4;
    const uint64_t fstCapacity = uint64_t(Word(b.boot, 0x42C)) * 4;
    Require(fstSize == b.fst.size() && fstCapacity >= fstSize && fstCapacity <= 0x100000,
            "FST length/capacity disagrees with the Wii disc header");
    ValidateFst(b.fst);
    const auto fst = (Mem1End - uint32_t(fstCapacity)) & ~31u;
    const auto bi2 = fst - 0x2000;
    Require(ProtectedEnd <= bi2, "Boot metadata overlaps the reserved stack");
    const auto dol = ValidateDol(b.dol, bi2);
    const BootLayout layout{
        .entry = Word(b.dol, 0xE0), .arenaHi = bi2, .bi2 = bi2, .fst = fst,
        .titleId = uint64_t(Word(b.tmd, 0x18C)) << 32 | Word(b.tmd, 0x190)
    };

    // Init supplies zero-filled banks on every load. The DOL BSS envelope
    // includes _sdata2, so never clear it after copying the sections.
    Memory::Init(RamConfig(Memory::kMem1Size, Mem2Size));
    EnableDolDataWrites(dol.textEnd);
    for (const auto& section : dol.sections)
        Copy(section.address, std::span(b.dol).subspan(section.offset, section.size));
    Copy(Memory::kMem1CachedBase, std::span(b.boot).first(32));
    Copy(bi2, b.bi2);
    Copy(fst, b.fst);

    const auto put = [](uint32_t offset, uint32_t value) {
        Memory::Write32(Memory::kMem1CachedBase + offset, value);
    };
    put(0x20, 0x0D15EA5E);
    put(0x24, 1);
    put(0x28, Memory::kMem1Size);
    put(0x2C, 0x23);
    put(0x34, layout.arenaHi);
    put(0x38, fst);
    put(0x3C, uint32_t(fstCapacity));
    put(0xF0, Memory::kMem1Size);
    put(0xF4, bi2);
    put(0xF8, 243000000);
    put(0xFC, 729000000);
    put(0x3100, Memory::kMem1Size);
    put(0x3104, Memory::kMem1Size);
    put(0x3108, Mem1End);
    // Leave arena lo zero so Kirby chooses its own linker-defined start.
    put(0x3110, layout.arenaHi);
    put(0x3118, Mem2Size);
    put(0x311C, Mem2Size);
    put(0x3120, 0x93600000);
    put(0x3124, 0x90000800);
    put(0x3128, 0x935E0000);
    put(0x3130, 0x935E0000);
    put(0x3134, 0x93600000);
    put(0x3138, 0x11);
    put(0x3140, IosVersion);
    put(0x3144, 0x030110);
    put(0x3148, 0x93600000);
    put(0x314C, 0x93620000);
    put(0x3158, 0xFF01);
    put(0x315C, 0x80000113);
    put(0x3184, 0x80000000);
    put(0x3188, minimumIos);
    return layout;
}
}
