// SPDX-License-Identifier: GPL-3.0-only
#include "fastmem.h"
#include "guest_abi/flat_memory.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NTDDI_VERSION NTDDI_WIN10_RS4
#include <windows.h>
#include <format>
#include <stdexcept>

namespace key::runtime {
namespace {
// Same placement API as WiiCompiled d779ae2, without wrap mirrors or fault handling.
const auto kernel = GetModuleHandleW(L"kernelbase.dll");
const auto reserve = reinterpret_cast<decltype(&VirtualAlloc2)>(GetProcAddress(kernel, "VirtualAlloc2"));
const auto mapView = reinterpret_cast<decltype(&MapViewOfFile3)>(GetProcAddress(kernel, "MapViewOfFile3"));

[[noreturn]] void Fail(const char* operation) {
    throw std::runtime_error(std::format("Fastmem: {} failed (Win32 {}). Use the Checked build.",
                                         operation, GetLastError()));
}
}

FastmemMapping::FastmemMapping() {
    if (!reserve || !mapView)
        throw std::runtime_error("Fastmem requires Windows 10 1803 or newer. Use the Checked build.");
    if (!reserve(GetCurrentProcess(), MKW_FLAT_GUEST_BASE, GuestFlat::kGuestSpaceSize,
                 MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0))
        Fail("reserve 4 GiB at 0x100000000000");
    parts_[count_++] = {GuestFlat::kFixedFlatGuestBase, false};
}

FastmemMapping::~FastmemMapping() {
    for (size_t i = 0; i < count_; ++i) {
        auto* address = reinterpret_cast<void*>(parts_[i].start);
        if (parts_[i].mapped) UnmapViewOfFile(address);
        else VirtualFree(address, 0, MEM_RELEASE);
    }
    for (auto* view : host_) if (view) UnmapViewOfFile(view);
    for (auto handle : sections_) if (handle) CloseHandle(handle);
}

void FastmemMapping::Split(uintptr_t end) {
    const auto start = parts_[count_ - 1].start;
    if (start == end) return;
    if (end < start || count_ == parts_.size())
        throw std::invalid_argument("Fastmem: overlapping or unordered RAM windows");
    if (!VirtualFree(reinterpret_cast<void*>(start), end - start, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER))
        Fail("split RAM placeholder");
    parts_[count_++] = {end, false};
}

void FastmemMapping::Map(unsigned bank, uint32_t address, size_t bytes) {
    // Round only the OS view. Guest bounds always come from the original config.
    constexpr size_t granularity = 65536;
    const auto size = (bytes + granularity - 1) & ~(granularity - 1);
    const auto start = GuestFlat::kFixedFlatGuestBase + address;
    Split(start);
    Split(start + size);
    auto& section = sections_.at(bank);
    if (!section) {
        section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, DWORD(size), nullptr);
        if (!section) Fail("create RAM section");
        host_[bank] = static_cast<uint8_t*>(MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, size));
        if (!host_[bank]) Fail("map host RAM");
    }
    if (!mapView(section, GetCurrentProcess(), reinterpret_cast<void*>(start), 0, size,
                 MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0))
        Fail("map guest RAM");
    parts_[count_ - 2].mapped = true;
}
}
