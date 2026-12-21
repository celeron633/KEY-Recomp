// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

struct CpuContext;

namespace key::runtime::stage {
std::optional<unsigned> ParseId(std::string_view text);
void List();

class Launch {
public:
    explicit Launch(unsigned id);
    Launch(const Launch&) = delete;
    Launch& operator=(const Launch&) = delete;
    ~Launch();

    std::filesystem::path CopySave(const std::filesystem::path& source);
    void BeforeScene(CpuContext* cpu);
    void OnFrame(unsigned xfb);
    bool Loaded() const { return loaded_; }

private:
    unsigned id_;
    bool requested_{}, loaded_{};
    std::filesystem::path copy_;
};

// One RK5E01 launch shared by the command line, native scene request and XFB observer.
std::optional<Launch>& Current();
}
