// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/profile.h"

namespace key::gx::detail {
// One clock sample per boundary. Nested timers (texture in state, bind and
// submit in batch) subtract their duration from the enclosing measurement.
class ProfileTimer {
    using Clock = std::chrono::steady_clock;
    using Field = DrawProfile::Duration DrawProfile::*;
    DrawProfile* profile_;
    Field field_, parent_;
    Clock::time_point start_{};
public:
    ProfileTimer(DrawProfile* profile, Field field, Field parent = nullptr)
        : profile_(profile), field_(field), parent_(parent) {
        if (profile_) start_ = Clock::now();
    }
    void Next(Field field) {
        if (!profile_) return;
        const auto now = Clock::now();
        profile_->*field_ += now - start_;
        if (parent_) profile_->*parent_ -= now - start_;
        field_ = field;
        start_ = now;
        if (!field) profile_ = nullptr;
    }
    ~ProfileTimer() { Next(nullptr); }
};
}
