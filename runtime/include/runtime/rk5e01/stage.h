// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

struct CpuContext;

namespace key::runtime::stage {
struct Position { float x, y; };
std::optional<Position> ParsePosition(std::string_view x, std::string_view y);
std::optional<unsigned> ParseId(std::string_view text);
void List();

class Launch {
public:
    explicit Launch(unsigned id, std::optional<Position> start = {});
    Launch(const Launch&) = delete;
    Launch& operator=(const Launch&) = delete;
    ~Launch();

    std::filesystem::path CopySave(const std::filesystem::path& source);
    void BeforeScene(CpuContext* cpu);
    void BeforeStartPosition(CpuContext* cpu);
    void OnFrame(unsigned xfb);
    bool Loaded() const { return loaded_; }

private:
    unsigned id_;
    std::optional<Position> start_;
    bool requested_{}, loaded_{};
    std::filesystem::path copy_;
};

// One RK5E01 launch shared by the command line, native scene request and XFB observer.
std::optional<Launch>& Current();
}
