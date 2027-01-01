// SPDX-License-Identifier: GPL-3.0-only
#include "fps.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace key::runtime {
void FpsCounter::Update(uint64_t presentations, Clock::time_point now) {
    if (start) {
        const auto elapsed = now - *start;
        if (elapsed < std::chrono::milliseconds(500)) return;
        value = unsigned(std::lround((presentations - baseline) / std::chrono::duration<double>(elapsed).count()));
    }
    start = now;
    baseline = presentations;
}

namespace {
// Bits 0..5 run clockwise from the top bar. Bit 6 is the middle bar.
void SevenSegment(ImDrawList* draw, ImVec2 origin, float scale, unsigned mask, ImU32 color) {
    const auto bar = [&](int bit, float x, float y, bool vertical) {
        if (!(mask & (1u << bit))) return;
        const auto point = [&](float along, float across) -> ImVec2 {
            return {origin.x + (x + (vertical ? -across : along)) * scale,
                    origin.y + (y + (vertical ? along : across)) * scale};
        };
        const ImVec2 points[]{point(.6f, 0), point(1.8f, -1.2f), point(6.2f, -1.2f),
                              point(7.4f, 0), point(6.2f, 1.2f), point(1.8f, 1.2f)};
        draw->AddConvexPolyFilled(points, 6, color);
    };
    bar(0, 0, 0, false);
    bar(1, 8, 0, true);
    bar(2, 8, 8, true);
    bar(3, 0, 16, false);
    bar(4, 0, 8, true);
    bar(5, 0, 0, true);
    bar(6, 0, 8, false);
}
}

void FpsCounter::Draw() const {
    if (!value) return;
    constexpr unsigned digits[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    const auto size = ImGui::GetIO().DisplaySize;
    const float u = std::clamp(std::min(size.x / 960, size.y / 540), .8f, 3.f);
    auto* draw = ImGui::GetForegroundDrawList();
    const float right = size.x - 10 * u;
    const auto number = std::to_string(value);
    float x = right - (13 * number.size() + 34) * u;
    const float left = number.front() == '1' ? x : x - 8 * u;
    draw->AddRectFilled({left, 10 * u}, {right, 38 * u}, IM_COL32(9, 15, 24, 200), 5 * u);
    for (char digit : number) {
        SevenSegment(draw, {x, 16 * u}, u, digits[digit - '0'], IM_COL32(119, 255, 186, 255));
        x += 13 * u;
    }
    x += 4 * u;
    for (unsigned mask : {0x71u, 0x73u, 0x6du}) { // FPS
        SevenSegment(draw, {x, 22 * u}, .625f * u, mask, IM_COL32(231, 235, 245, 255));
        x += 8 * u;
    }
}
}
