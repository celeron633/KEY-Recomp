// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/cpu_context.h"
#include "runtime/crash_report.h"
#include "runtime/memory.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool value, const char* what) {
    if (!value) throw std::runtime_error(what);
}
}

int main() {
    using namespace key::runtime;
    namespace fs = std::filesystem;
    try {
        constexpr uint32_t addresses[]{0x80004000, 0x80004100};
        const char* names[]{"Entry", "Draw"};
        const GuestSymbols symbols{addresses, names};
        CrashReport report(symbols);
        Memory::Init(RamConfig(256, 256));
        CpuContext cpu{};
        cpu.pc = 0x80004000;
        cpu.lr = 0x80004108;
        cpu.gpr[1] = 0x90000010;
        Memory::Write32(0x90000010,0x90000030);
        Memory::Write32(0x90000034,0x80004008);
        Memory::Write32(0x90000030,0x90000010); // Corrupt backchain must terminate.
        report.CaptureCpu(cpu,0x80004100);
        std::array<uint8_t,32> burst{};
        for (unsigned i=1; i<=10; ++i) {
            burst[0] = i;
            report.RecordBurst(burst);
        }
        report.CapturePacket(std::array<uint8_t,3>{0x98,0,4}, {0x1400,2,1,2,3});
        cpu = {};
        Memory::Reset();
        const auto text = report.Format(cpu,"Test exception");
        const auto has = [&](std::string_view field) { return text.find(field) != std::string::npos; };
        Check(has("Test exception") && has("lr=0x80004108 <Draw+0x8>") &&
              has("return=0x80004008 <Entry+0x8>") && !has("#1 sp="),
              "Unwind lost the faulting context or followed a corrupt frame");
        Check(has("#3 0300") && has("#10 0A00") && !has("#2 0200") &&
              has("opcode=0x98") && has("packet_prefix=980004"),
              "FIFO history or command prefix");
        cpu.gpr[1] = 0xCC008000;
        Check(CrashReport(symbols).Format(cpu,"early failure").find("#0 sp=") == std::string::npos,
              "Attempted to unwind outside guest RAM");
        const auto directory = fs::temp_directory_path() /
            ("key-crash-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto path = report.Save(directory, text);
        const auto second = report.Save(directory, "second");
        Check(path != second && fs::file_size(path) == text.size() && fs::file_size(second) == 6,
              "Crash logs must not overwrite previous runs");
        fs::remove(path);
        fs::remove(second);
        fs::remove(directory);
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
