// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/rk5e01/stage.h"
#include "../windows_fixtures.h"
#include <fstream>
#include <iostream>

namespace {
using namespace key::runtime;
namespace fs = std::filesystem;
constexpr uint32_t Scene = 0x80010000, Slot = 0x80010100, Game = 0x80010200;
unsigned requests, transitions;

void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void Reject(auto run, std::string_view reason) {
    try { run(); }
    catch (const std::runtime_error& e) {
        if (std::string_view(e.what()).find(reason) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Missing stage error");
}

void TestCopy(const fs::path& source) {
    const fs::path file = "nand/title/00010000/524b3545/data/FLF.bin";
    fs::path copy;
    {
        stage::Launch launch(0);
        Reject([&] { launch.CopySave(source); }, "slot 1");
        fs::create_directories((source / file).parent_path());
        std::ofstream(source / file) << "save";
        std::ofstream(source / "sram.bin") << "sram";
        copy = launch.CopySave(source);
        Check(fs::file_size(copy / file) == 4 && fs::exists(copy / "sram.bin"), "Profile copy");
        std::ofstream(copy / file) << "changed";
    }
    Check(!fs::exists(copy) && fs::file_size(source / file) == 4, "Cleanup or isolation");
    WindowsTest::Junction(source, source / "loop");
    Reject([&] { stage::Launch(0).CopySave(source); }, "reparse");
    fs::remove(source / "loop");
}

void TestScene() {
    Memory::Init(0x900000);
    Memory::Write32(0x808E4D30, Scene);
    Memory::Write32(0x8080B81C + 4 * 22, 0x11223344);
    Memory::Write32(Slot + 4, 1);
    const auto stub = [](uint32_t at, void (*fn)(CpuContext*)) {
        TranslatedFunctionRegistry::Register({.address = at, .rawCpuInvoker = fn, .kind = FunctionKind::Native});
    };
    stub(0x80059BE4, [](CpuContext* cpu) { cpu->gpr[3] = 123; });
    stub(0x8005FB4C, [](CpuContext* cpu) { Check(cpu->gpr[3] == 123 && !cpu->gpr[4], "White fade"); });
    stub(0x80057CC0, [](CpuContext* cpu) { Check(!cpu->gpr[3], "Slot index"); });
    stub(0x8018F91C, [](CpuContext* cpu) { cpu->gpr[3] = Slot; });
    stub(0x8005A100, [](CpuContext*) { ++transitions; });
    TranslatedFunctionRegistry::Finalize();
    auto& launch = stage::Current();
    auto request = [](uint32_t lr, uint32_t scene) {
        CpuContext cpu{};
        cpu.lr = lr;
        cpu.gpr[3] = scene;
        cpu.gpr[4] = 42;
        InvokeDirectCpu<0x80057C88>(&cpu);
        Check(cpu.gpr[4] == 42 && cpu.lr == lr, "Guest scratch registers leaked");
        return cpu.gpr[3];
    };
    constexpr uint32_t boot = 0x80065FDC;
    Check(request(boot, 1) == 1, "Default launch");
    launch.emplace(22);
    Check(request(boot, 2) == 2 && request(boot + 4, 1) == 1 && !transitions, "Wrong caller");
    Check(request(boot, 1) == 3 && request(boot, 1) == 1 && requests == 5 && transitions == 1,
          "One-shot redirection");
    Check(Memory::Read32(Scene + 0x6C) == 1 && Memory::Read32(Slot + 0x1C) == 0x11223344, "Stage selection");
    Memory::Write32(0x808E4D38, Game);
    launch->OnFrame(1);
    Check(!launch->Loaded(), "Premature load");
    Memory::Write32(Game + 0x34, 5);
    Memory::Write32(Game + 0x24, 22);
    Memory::Write32(Game + 0x28, 122);
    Reject([&] { launch->OnFrame(2); }, "Expected stage");
    Memory::Write32(Game + 0x2C, 1);
    launch->OnFrame(3);
    Check(launch->Loaded(), "Missing load marker");
    launch.emplace(0);
    Memory::Write32(Slot + 0x24, 1);
    Reject([&] { request(boot, 1); }, "active mission");
    launch.emplace(42);
    Memory::Write32(Slot + 4, 0);
    Memory::Write32(Slot + 0x24, 0);
    Reject([&] { request(boot, 1); }, "slot 1");
    Check(transitions == 1, "Unexpected mission or blank save launch");
    launch.emplace(1);
    Reject([&] { launch->OnFrame(2000); }, "timed out");
    launch.reset();
    Memory::Reset();
}
}

extern "C" void func_80057C88(CpuContext*) { ++requests; }

int main() {
    const auto root = WindowsTest::TemporaryDirectory();
    try {
        Check(stage::ParseId("0") == 0 && stage::ParseId("42") == 42, "Stage ID boundaries");
        for (auto bad : {"", "-1", "43", "122", "1x", " 3", "4294967296"})
            Check(!stage::ParseId(bad), "Invalid stage ID accepted");
        TestCopy(root);
        TestScene();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        fs::remove_all(root);
        return 1;
    }
    fs::remove_all(root);
}
