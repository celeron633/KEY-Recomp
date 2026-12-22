// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/rk5e01/stage.h"
#include "guest_abi/guest_abi.h"
#include "runtime/devices/wpad.h"
#define NOMINMAX
#include <windows.h>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <iostream>
#include <stdexcept>

namespace key::runtime::stage {
namespace fs = std::filesystem;
namespace {
// RK5E01 Rev 0. Index into the game's four-byte name table, not a resource ID.
constexpr const char* Names[] = {
    "Patch Castle",
    "Fountain Gardens", "Flower Fields", "Rainbow Falls", "Big-Bean Vine", "Mole Hole", "Weird Woods",
    "Pyramid Sands", "Lava Landing", "Cool Cave", "Dino Jungle", "Temper Temple", "Dusk Dunes",
    "Toy Tracks", "Mushroom Run", "Sweets Park", "Melody Town", "Cocoa Station", "Dark Manor",
    "Splash Beach", "Blub-Blub Ocean", "Secret Island", "Deep-Dive Deep", "Boom Boatyard", "Fossil Reef",
    "Snowy Fields", "Cozy Cabin", "Mt. Slide", "Frosty Wheel", "Frigid Fjords", "Evergreen Lift",
    "Future City", "Tube Town", "Mysterious UFO", "Stellar Way", "Moon Base", "Outer Rings",
    "Whispy's Forest", "Tempest Towers", "Cloud Palace", "Castle Dedede", "Meta Melon Isle", "Battleship Halberd"
};
constexpr uint32_t StageNames = 0x8080B81C, GameScene = 0x808E4D30, GameManager = 0x808E4D38;
constexpr uint32_t BootTitleReturn = 0x80065FDC, Title = 1, Level = 3;
constexpr uint32_t GetFade = 0x80059BE4, SetFadeAlpha = 0x8005FB4C;
constexpr uint32_t SelectSlot = 0x80057CC0, GetSlot = 0x8018F91C, PrepareTransition = 0x8005A100;

void CheckPath(const fs::path& path) {
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Expected a local save path without reparse points: " + path.string());
}
}

std::optional<unsigned> ParseId(std::string_view text) {
    unsigned id{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    if (result.ec != std::errc{} || result.ptr != end || id >= std::size(Names)) return {};
    return id;
}

void List() {
    for (unsigned i = 0; i < std::size(Names); ++i)
        std::cout << std::format("{:2}  {}\n", i, Names[i]);
}

std::optional<Launch>& Current() {
    // Constructed before Ios() so the NAND handles close before cleanup.
    static std::optional<Launch> launch;
    return launch;
}

std::optional<Position> ParsePosition(std::string_view x, std::string_view y) {
    const auto parse = [](std::string_view text, float& value) {
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(),end,value);
        return result.ec == std::errc{} && result.ptr == end && std::isfinite(value);
    };
    Position pos{};
    if (!parse(x,pos.x) || !parse(y,pos.y)) return {};
    return pos;
}

Launch::Launch(unsigned id, std::optional<Position> start) : id_(id), start_(start) {
    if (id >= std::size(Names)) throw std::invalid_argument("Expected stage ID 0..42");
}

Launch::~Launch() {
    if (copy_.empty()) return;
    std::error_code error;
    fs::remove_all(copy_, error);
    if (error) std::cerr << "[stage] Cannot remove temporary save " << copy_ << '\n';
}

fs::path Launch::CopySave(const fs::path& source) {
    if (!copy_.empty()) throw std::logic_error("Stage save already prepared");
    const fs::path save = "nand/title/00010000/524b3545/data/FLF.bin";
    if (!fs::is_regular_file(source / save))
        throw std::runtime_error("Stage launch requires a save in slot 1 under " + source.string());
    CheckPath(source);
    const fs::path root = "local/stage";
    fs::create_directories(root);
    CheckPath(root);
    auto path = root / std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    if (!fs::create_directory(path)) throw std::runtime_error("Cannot create private stage save");
    copy_ = std::move(path);
    // Reject junctions before descending, as the NAND backend does. Never
    // merge a previous run's files into this one or link back to the source.
    for (const auto& entry : fs::recursive_directory_iterator(source)) {
        CheckPath(entry.path());
        const auto target = copy_ / entry.path().lexically_relative(source);
        if (entry.is_directory()) fs::create_directory(target);
        else fs::copy_file(entry.path(), target);
    }
    return copy_;
}

void Launch::BeforeScene(CpuContext* cpu) {
    // Only the boot scene's first request for the title. Leave retries, quit
    // and all other callers of the common scene setter alone.
    if (requested_ || cpu->lr != BootTitleReturn || cpu->gpr[3] != Title) return;
    requested_ = true;
    ReleaseWpadKeys();
    auto scratch = *cpu;
    CpuContextScope scope(&scratch);
    InvokeIndirectCpu(GetFade, &scratch);
    if (scratch.gpr[3]) {
        scratch.gpr[4] = 0;
        InvokeIndirectCpu(SetFadeAlpha, &scratch);
    }
    const auto scene = Memory::Read32(GameScene);
    if (!scene) throw std::runtime_error("Missing boot scene");
    Memory::Write32(scene + 0x6C, 1); // One player.
    scratch.gpr[3] = 0;
    InvokeIndirectCpu(SelectSlot, &scratch);
    InvokeIndirectCpu(GetSlot, &scratch);
    const auto slot = scratch.gpr[3];
    if (!slot || !Memory::Read32(slot + 4) || Memory::Read32(slot + 0x24))
        throw std::runtime_error("Expected an existing slot 1 without an active mission");
    Memory::Write32(slot + 0x1C, Memory::Read32(StageNames + 4 * id_));
    InvokeIndirectCpu(PrepareTransition, &scratch);
    cpu->gpr[3] = Level;
    std::cout << std::format("[stage] slot 1, stage {} ({})\n", id_, Names[id_]);
}

void Launch::BeforeStartPosition(CpuContext* cpu) {
    // Only the first section's initial player placement at 0x80011AC0.
    // Other calls initialize objects, adjust the camera or handle later respawns.
    if (!start_ || !requested_ || loaded_ || cpu->lr != 0x80011AC4) return;
    const auto at = cpu->gpr[4];
    if (at != cpu->gpr[1] + 8 || !Memory::GetPointer(at,12))
        throw std::runtime_error("Unexpected player start vector");
    Memory::Write32(at,std::bit_cast<uint32_t>(start_->x));
    Memory::Write32(at+4,std::bit_cast<uint32_t>(start_->y));
    std::cout << std::format("[stage] start position ({}, {})\n",start_->x,start_->y);
    start_.reset();
}

void Launch::OnFrame(unsigned xfb) {
    if (loaded_) return;
    if (!requested_) {
        // Acknowledge the startup prompts independently of keyboard bindings.
        if (xfb % 30 == 10) WpadButton(Two, true);
        if (xfb % 30 == 18) WpadButton(Two, false);
    } else {
        const auto game = Memory::Read32(GameManager);
        if (game && Memory::Read32(game + 0x34) == 5) {
            const auto id = Memory::Read32(game + 0x24);
            const auto resource = Memory::Read32(game + 0x28);
            const auto section = Memory::Read32(game + 0x2C);
            if (id != id_ || resource != id_ + 100 || section != 1)
                throw std::runtime_error(std::format("Expected stage {}, got {}/{}/{}", id_, id, resource, section));
            if (start_) throw std::runtime_error("Stage loaded without applying the requested start position");
            loaded_ = true;
            std::cout << std::format("[stage] XFB {} phase 5, StageInfo {}/{}/{}", xfb, id, resource, section)
                      << std::endl;
            return;
        }
    }
    if (xfb >= 2000) throw std::runtime_error("Stage launch timed out");
}
}
