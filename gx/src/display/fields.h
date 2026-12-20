// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

namespace key::gx::detail {
inline unsigned Word(const uint8_t* p) { return (unsigned(p[0])<<8) | p[1]; }

inline unsigned TextureMatrix(uint32_t low, uint32_t high, unsigned index) {
    return (index < 4 ? low >> (6+index*6) : high >> ((index-4)*6)) & 63;
}
}
