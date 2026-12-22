// SPDX-License-Identifier: GPL-3.0-only
#include "gx_audit/probe.h"
#include <algorithm>
#include <format>
#include <ostream>
#include <stdexcept>

namespace key::gx::audit {
void WriteDraw(std::ostream& out, unsigned index, unsigned primitive, std::span<const ScreenVertex> vertices,
               unsigned coordinates, unsigned width, unsigned height) {
    if (vertices.empty() || coordinates > MaxTevStages) throw std::runtime_error("Invalid probe packet");
    const auto x = [width](const ScreenVertex& v) { return (1 + v.x) * (0.5f * width); };
    const auto y = [height](const ScreenVertex& v) { return (1 - v.y) * (0.5f * height); };
    const auto [left,right] = std::ranges::minmax_element(vertices,{},x);
    const auto [top,bottom] = std::ranges::minmax_element(vertices,{},y);
    out << std::format("draw {} {} {} {} {} primitive=0x{:02X} vertices={}\n",
                       index,x(*left),y(*top),x(*right),y(*bottom),primitive,vertices.size());
    // Six entries include both triangles of an expanded quad.
    for (const auto& v : vertices.first(std::min<size_t>(vertices.size(),6))) {
        out << std::format("  vertex {} {} z={}",x(v),y(v),v.z);
        const auto rgba = [](const auto& c) {
            return std::format("{:02X}{:02X}{:02X}{:02X}",c[0],c[1],c[2],c[3]);
        };
        out << " rgba0=" << rgba(v.rgba) << " rgba1=" << rgba(v.rgba1);
        for (unsigned i=0; i<coordinates; ++i)
            out << std::format(" stq[{}]={},{},{}",i,v.stq[i][0],v.stq[i][1],v.stq[i][2]);
        out << '\n';
    }
}
}
