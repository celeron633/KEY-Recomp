// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/crash_report.h"
#include "runtime/memory.h"
#include "guest_abi/cpu_context.h"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>

namespace key::runtime {
namespace {
std::string Hex(std::span<const uint8_t> bytes) {
    std::string result;
    for (uint8_t byte : bytes) result += std::format("{:02X}", byte);
    return result;
}

// A PowerPC frame links to its caller at SP+0, and stores the
// return address in the caller's linkage area. Never probe device registers.
std::string CpuDump(const CpuContext& cpu, GuestSymbols symbols, uint32_t entry) {
    std::ostringstream out;
    out << "\n[PowerPC]\n";
    if (entry) out << "translated_entry=" << symbols.Describe(entry) << '\n';
    out << "pc=" << symbols.Describe(cpu.pc) << "\nlr=" << symbols.Describe(cpu.lr) << '\n';
    out << std::format("ctr={:08X} cr={:08X} xer={:08X} msr={:08X} fpscr={:08X} srr0={:08X} srr1={:08X}\n",
                       cpu.ctr, cpu.cr, cpu.xer, cpu.msr, cpu.fpscr, cpu.srr0, cpu.srr1);
    for (unsigned i = 0; i < 32; ++i)
        out << std::format("r{}={:08X}{}", i, cpu.gpr[i], i%4 == 3 ? '\n' : ' ');
    out << "\n[Guest backchain]\n";
    uint32_t sp = cpu.gpr[1];
    for (unsigned depth = 0; depth < 24; ++depth) {
        const auto* data = ResolveGuestRam(sp, 8);
        if (!data || !sp || (sp & 3)) break;
        const auto caller = gx::GxBig32(data);
        if (caller <= sp || (caller & 3) || (caller >> 28) != (sp >> 28)) break;
        const auto* next = ResolveGuestRam(caller, 8);
        if (!next) break;
        const auto lr = gx::GxBig32(next+4);
        out << std::format("#{} sp=0x{:08X} return={}\n", depth, sp, symbols.Describe(lr));
        sp = caller;
    }
    return out.str();
}
}

std::string GuestSymbols::Describe(uint32_t address) const {
    const auto raw = std::format("0x{:08X}", address);
    if (addresses.size() != names.size() || address < 0x80004000 || address >= 0x807E3420 ||
        (address >= 0x80006720 && address < 0x80006880)) return raw;
    const auto it = std::upper_bound(addresses.begin(), addresses.end(), address);
    if (it == addresses.begin()) return raw;
    const size_t i = (it - addresses.begin()) - 1;
    return names[i] ? std::format("{} <{}+0x{:X}>", raw, names[i], address - addresses[i]) : raw;
}

void CrashReport::RecordBurst(std::span<const uint8_t> bytes) noexcept {
    if (bytes.size() != 32) return;
    std::memcpy(tail_[bursts_++ % tail_.size()].data(), bytes.data(), 32);
}

void CrashReport::CapturePacket(std::span<const uint8_t> packet, const gx::VertexLayout& layout) noexcept {
    try {
        if (packet.empty()) return;
        packet_ = std::format("opcode=0x{:02X} size={} VCD={:08X}/{:08X} VAT[{}]={:08X}/{:08X}/{:08X}\n"
                              "packet_prefix={}\n", packet[0], packet.size(), layout.low, layout.high,
                              packet[0]&7, layout.a, layout.b, layout.c, Hex(packet.first(std::min<size_t>(64, packet.size()))));
    } catch (...) {} // Never obscure the original exception with a diagnostic failure.
}

void CrashReport::CaptureCpu(const CpuContext& cpu, uint32_t translatedEntry) noexcept {
    try { cpu_ = CpuDump(cpu, symbols_, translatedEntry); } catch (...) {}
}

std::string CrashReport::Format(const CpuContext& fallback, std::string_view error) const {
    std::ostringstream out;
    out << "KEY-Recomp RK5E01 Rev 0 | Windows x64 | D3D11\nerror=" << error << '\n'
        << (cpu_.empty() ? CpuDump(fallback,symbols_,0) : cpu_);
    if (!packet_.empty()) out << "\n[Failing GX packet]\n" << packet_;
    if (bursts_) {
        out << "\n[Recent FIFO bursts, oldest first]\n";
        for (uint64_t i = bursts_ - std::min<uint64_t>(bursts_,tail_.size()); i < bursts_; ++i)
            out << '#' << i+1 << ' ' << Hex(tail_[i % tail_.size()]) << '\n';
    }
    return out.str();
}

std::filesystem::path CrashReport::Save(const std::filesystem::path& directory, std::string_view text) const {
    std::filesystem::create_directories(directory);
    SYSTEMTIME now;
    GetLocalTime(&now);
    const auto name = std::format("RK5E01-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}-{}",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
        GetCurrentProcessId());
    auto path = directory / (name + ".log");
    for (unsigned i = 1; std::filesystem::exists(path); ++i)
        path = directory / std::format("{}-{}.log", name, i);
    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(path, std::ios::binary);
    file << text;
    file.close();
    return path.make_preferred();
}
}
