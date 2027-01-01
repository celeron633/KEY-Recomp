// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>

namespace key::runtime {
struct FpsCounter {
    using Clock = std::chrono::steady_clock;
    std::optional<Clock::time_point> start;
    uint64_t baseline{};
    unsigned value{};

    void Update(uint64_t presentations, Clock::time_point now);
    void Draw() const;
};
}
