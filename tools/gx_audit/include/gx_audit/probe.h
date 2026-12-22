// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include <iosfwd>

namespace key::gx::audit {
// One packet, in native EFB coordinates. The caller appends Display::DescribeState().
void WriteDraw(std::ostream& out, unsigned index, unsigned primitive, std::span<const ScreenVertex> vertices,
               unsigned coordinates, unsigned width, unsigned height);
}
