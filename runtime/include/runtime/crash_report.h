// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/command_processor.h"
#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

struct CpuContext;
namespace key::runtime {
struct GuestSymbols {
    std::span<const uint32_t> addresses;
    std::span<const char* const> names;
    std::string Describe(uint32_t address) const;
};

// Only a fixed-size FIFO tail is retained during normal execution. Format the
// register dump and walk the guest stack only after an exception.
class CrashReport {
public:
    explicit CrashReport(GuestSymbols symbols) : symbols_(symbols) {}
    void RecordBurst(std::span<const uint8_t> bytes) noexcept;
    void CapturePacket(std::span<const uint8_t> packet, const gx::VertexLayout& layout) noexcept;
    void CaptureCpu(const CpuContext& cpu, uint32_t translatedEntry) noexcept;
    std::string Format(const CpuContext& fallback, std::string_view error) const;
    std::filesystem::path Save(const std::filesystem::path& directory, std::string_view text) const;
private:
    GuestSymbols symbols_;
    std::array<std::array<uint8_t,32>,8> tail_{};
    uint64_t bursts_ = 0;
    std::string packet_, cpu_;
};
}
