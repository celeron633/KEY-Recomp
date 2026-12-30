// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/rk5e01/ultrawide.h"
#include "runtime/memory.h"
#include "guest_abi/guest_abi.h"
#include <bit>
#include <cmath>

namespace key::runtime::rk5e01 {
namespace {
float ReadFloat(uint32_t at) { return std::bit_cast<float>(Memory::Read32(at)); }
void WriteFloat(uint32_t at, float v) { Memory::Write32(at,std::bit_cast<uint32_t>(v)); }

// GmkMng also manages camera controls, warps and event triggers. Only widen
// the known model and animation handlers reached by FlfGameObj::SetCulled.
bool VisualGimmick(uint32_t object) {
    if (!object) return false;
    const auto table = Memory::Read32(object);
    if (!table) return false;
    switch (Memory::Read32(table+100)) {
    case 0x800D6EF8: // FlfMdlDraw::Update
    case 0x800FA2D4:
    case 0x8015446C:
    case 0x80323360: // NwAnmCtrl::SetUpdateRate
        return true;
    default: return false;
    }
}
}

void Ultrawide::NextFrame() {
    // Object updates usually run before the first background draw. Carry
    // only the last map offset, never the HUD or demo state.
    const float offset = Gameplay() && positioned ? shift : 0;
    *this = {scale};
    previousShift = offset;
}

float Ultrawide::CullShift() const {
    const float extra = 1/scale-1;
    return std::clamp(positioned ? shift : previousShift, -extra,extra);
}

void Ultrawide::EnemyBounds(const CpuContext& cpu) {
    // 80130E20 stores its own caller's LR at SP+68. Individual enemy AI
    // and scripted checks share this classifier with the object manager.
    const auto stack = cpu.gpr[1];
    if (cpu.gpr[8] != 6 || cpu.gpr[4] != stack+20 || cpu.gpr[5] != stack+16 ||
        cpu.gpr[6] != stack+8 || cpu.gpr[7] != stack+12) return;
    const auto parent = Memory::Read32(stack+68);
    switch (parent) {
    case 0x801310F8: // initial population
    case 0x80131598: // spawn band
    case 0x801315E0:
    case 0x80131B54: // removal band
    case 0x80132CB0:
        break;
    default: return;
    }
    const float width = ReadFloat(stack+8), left = ReadFloat(stack+20);
    if (!(width > 0) || !std::isfinite(width) || !std::isfinite(left)) return;
    const float wide = width/scale;
    const float start = left+(width-wide+CullShift()*width)*.5f;
    if (parent == 0x80131598 || parent == 0x801315E0) {
        // These two checks require zone 1, not zone 0. Don't skip a spawn
        // already inside the expanded frame when toggling or teleporting.
        const auto position = stack + 64 + (parent == 0x80131598 ? 16 : 8);
        if (cpu.gpr[31] != position) return;
        const float x = ReadFloat(position);
        const float radius = float(cpu.fpr[30].d)*.5f;
        if (x+radius > start && x-radius < start+wide) return;
    }
    WriteFloat(stack+20,start);
    WriteFloat(stack+8,wide);
}

void Ultrawide::CullBounds(const CpuContext& cpu) {
    const auto stack = cpu.gpr[1], left = cpu.gpr[4], width = cpu.gpr[6];
    if (cpu.lr == 0x80151FD4 && left == stack+64 && width == stack+56) {
        // Local geometry range in 80151F0C, relative to the camera.
        const float w = ReadFloat(width);
        WriteFloat(left,ReadFloat(left)/scale + CullShift()*w*.5f);
        WriteFloat(width,w/scale);
        return;
    }
    if (cpu.lr != 0x800549A4 || left != stack+20 || width != stack+12) return;
    // CamMng::ShouldCull saves LR in its 48-byte frame. The generic
    // FlfGameObj wrapper adds 32 bytes before the manager's virtual call.
    auto parent = Memory::Read32(stack+52);
    if (parent == 0x8002C0C8) parent = Memory::Read32(stack+84);
    switch (parent) {
    case 0x800518A0:
        if (!VisualGimmick(cpu.gpr[25])) return;
        break;
    case 0x8012FCE4:
    case 0x8012FD30:
    case 0x80143238:
    case 0x80143260:
    case 0x80303844:
        break;
    default: return;
    }
    // The original test compares one object against symmetric half-extents.
    // Give it the distance to the edge on that object's side of the camera.
    const float x = ReadFloat(cpu.gpr[30]), center = ReadFloat(cpu.gpr[31]);
    const float offset = CullShift();
    WriteFloat(width,ReadFloat(width)*(1/scale + (x < center ? -offset : offset)));
}

void Ultrawide::ExpandBounds(uint32_t stack, uint32_t layer, bool drawing) {
    // BGST loader (80166258) and draw grid (80169AC8) use the same file
    // header but different layer layouts. Keep gameplay camera data intact.
    const float width = ReadFloat(stack+12), left = ReadFloat(stack+20);
    if (!(width > 0) || !std::isfinite(width) || !std::isfinite(left)) return;
    const float wide = width/scale, extra = (wide-width)*.5f;
    float offset = 0;
    // A scripted camera owns the center of the shot, even at map edges.
    if (layer && !demo) {
        const float origin = ReadFloat(layer + (drawing ? 260 : 16));
        const float density = ReadFloat(layer + (drawing ? 280 : 56));
        const auto file = Memory::Read32(layer + (drawing ? 276 : 8));
        const auto header = Memory::Read32(file+4);
        const float pixels = float(Memory::Read32(header+8))*Memory::Read32(header+16);
        if (density > 0 && pixels > 0 && std::isfinite(origin)) {
            // At a map edge put the added space on the other side of the player.
            const float end = origin + pixels/density - wide;
            const float start = left-extra;
            offset = std::clamp(std::clamp(start,origin,std::max(origin,end))-start, -extra,extra);
        }
    }
    if (drawing && !positioned) {
        shift = 2*offset/width;
        positioned = true;
    }
    WriteFloat(stack+20,left-extra+offset);
    WriteFloat(stack+12,wide);
}

float Ultrawide::Project(unsigned primitive, unsigned textureWidth, unsigned textureHeight,
                         std::span<gx::ScreenVertex> vertices) {
    if (scale == 1) return 1;
    // The storybook draws the curtain without an EFB composite or demo
    // camera. Identify the panels first, then their scalloped top trim.
    if (primitive == 0x98) {
        const auto count = vertices.size();
        if ((textureWidth == 69 && textureHeight == 46 && count == 4) ||
            (textureWidth == 46 && textureHeight == 572 && (count == 6 || count == 50))) {
            curtain = true;
            // The flat storybook has no scenery beyond its 16:9 page. Its
            // open curtains reach |x| ~= .84. Bring that edge just inside
            // the page, keeping the outer folds attached to the viewport.
            constexpr float seam = .86f;
            if (!hud && !demo && scale < seam) {
                for (auto& v : vertices) {
                    const float x = std::abs(v.x);
                    if (x >= 1) continue;
                    const float fold = std::min(x/seam, (1-x)/(1-seam));
                    v.x -= std::copysign((seam-scale)*fold, v.x);
                }
            }
            return 1;
        }
        if (curtain && textureWidth == textureHeight && (textureWidth == 69 || textureWidth == 138) &&
            (count == 6 || count == 8)) return 1;
    }
    // Deep-Dive Deep distorts an already widened EFB copy with a grid of strips.
    if (primitive == 0x98 && textureWidth == 640 && textureHeight == 480) return 1;
    if (primitive == 0x80 && vertices.size() == 6) {
        const auto& a = vertices[0];
        const auto& b = vertices[2];
        const auto covers = [](float x, float y) {
            return std::min(x,y) <= -.999f && std::max(x,y) >= .999f;
        };
        if (covers(a.x,b.x) && covers(a.y,b.y)) {
            // The half-size scene composite precedes the HUD. Keep screen
            // effects full width, even when they are drawn after the HUD.
            if (textureWidth == 320 && textureHeight == 240) hud = true;
            if (textureWidth == 256 && textureHeight == 256 && std::abs(a.stq[0][0]-b.stq[0][0]) > 1) {
                const float center = (a.stq[0][0]+b.stq[0][0])*.5f;
                for (auto& v : vertices) v.stq[0][0] = center + (v.stq[0][0]-center)/scale;
            }
            return 1;
        }
    }
    for (auto& v : vertices) v.x = (v.x - (hud || demo ? 0 : shift))*scale;
    return hud ? scale : 1;
}
}
