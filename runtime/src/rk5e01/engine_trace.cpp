// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/rk5e01/engine_trace.h"
#include "runtime/rk5e01.h"
#include "runtime/gx_fifo.h"
#include "runtime/memory.h"
#include "guest_abi/guest_abi.h"
#include <cmath>
#include <format>

namespace key::runtime {
namespace { EngineTrace* active{}; }
EngineTrace* EngineTrace::Active() { return active; }
EngineTrace::~EngineTrace() { active = nullptr; }

EngineTrace::EngineTrace(std::ostream* out, bool geometry) : out(out), geometry(geometry) {
    if (active) throw std::logic_error("Engine trace already active");
    if (out) *out << "xfb,list,pass,target,object,part,instances,draws,vertices,seen,same_layout,screen_vertices,moved,jumps\n";
    active = this;
}

void EngineTrace::Mark(Scope scope) {
    const auto& fifo = GraphicsFifo();
    const auto offset = fifo.LinkedWriteOffset();
    if (!changes.empty() && changes.back().first == offset) changes.pop_back();
    changes.emplace_back(offset,scope);
}

void EngineTrace::SetGeometry(bool enabled) {
    if (geometry == enabled) return;
    geometry = enabled;
    // Keep the observer alive until Run returns: a guest draw scope may
    // still be unwinding at a frame boundary. Do not interrupt CSV capture.
    if (out) return;
    active = enabled ? this : nullptr;
    changes.clear();
    current = {};
    previous.clear();
    frame.clear();
    batch = nullptr;
    nextGroup = 1;
}

bool EngineTrace::Enter(const CpuContext& cpu, uint32_t target) {
    if (!(GraphicsFifo().Control() & 16)) return false;
    Key key{cpu.gpr[25],7,target,cpu.gpr[3]};
    if (target == rk5e01::CustomG3dProc || target == rk5e01::ModelG3dProc) {
        if ((cpu.lr == 0x8076D05C && cpu.gpr[4] == 6) ||
            (cpu.lr == 0x8076D0EC && cpu.gpr[4] == 7)) {
            key.list = cpu.gpr[28];
            key.pass = cpu.gpr[4];
        } else if (cpu.lr != 0x8002DC0C || cpu.gpr[4] != 7) return false;
    } else if (target == rk5e01::SortedMesh && cpu.lr == 0x8002DC24) {
        key.list = cpu.gpr[3];
        key.object = cpu.gpr[4];
        // The queue entry is temporary. Read the three big-endian resource
        // indices consumed by 8002F130, without materializing deferred copies.
        for (unsigned i = 6; i < 12; ++i) {
            const auto page = GuestRamPage(cpu.gpr[5] + i);
            if (page.empty()) {
                key.part = UINT64_MAX;
                break;
            }
            key.part = (key.part << 8) | page.front();
        }
    } else if (target == rk5e01::SortedModel && cpu.lr == 0x8002DC3C) {
        key.part = cpu.gpr[4];
    } else return false;
    stack.push_back({key,++serial});
    Mark(stack.back());
    return true;
}

void EngineTrace::Leave() {
    stack.pop_back();
    Mark(stack.empty() ? Scope{} : stack.back());
}

void EngineTrace::Draw(uint64_t offset, std::span<const uint8_t> packet, const gx::VertexLayout& vat) {
    while (!changes.empty() && changes.front().first <= offset) {
        current = changes.front().second;
        changes.pop_front();
    }
    batch = &frame[current.key];
    if (geometry && current.key.object && batch->packets.empty() && nextGroup < valid.size())
        batch->group = nextGroup++;
    if (batch->serial != current.serial) {
        ++batch->instances;
        batch->serial = current.serial;
    }
    const unsigned count = (unsigned(packet[1]) << 8) | packet[2];
    batch->vertices += count;
    batch->packets.push_back({packet[0],count,vat.low,vat.high,vat.a,vat.b,vat.c,0});
}

std::span<const gx::MotionVertex> EngineTrace::Vertices(std::span<const gx::ScreenVertex> vertices) {
    batch->packets.back()[7] = vertices.size();
    const size_t offset = batch->positions.size();
    for (const auto& v : vertices) batch->positions.push_back({v.x,v.y});
    if (!batch->group) return {};
    const auto it = previous.find(current.key);
    if (it == previous.end() || it->second.positions.size() < offset + vertices.size()) return {};
    // Tentative until all packets for this object have been seen. Frame()
    // can invalidate even pixels already submitted to the EFB.
    motion.resize(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto& p = vertices[i];
        const auto& q = it->second.positions[offset+i];
        motion[i] = {(q[0]-p.x)*.5f, (p.y-q[1])*.5f, float(batch->group)};
    }
    return motion;
}

const gx::MotionGroups& EngineTrace::Frame(unsigned xfb) {
    valid.fill(0);
    for (const auto& [key,b] : frame) {
        const auto it = previous.find(key);
        const bool seen = key.object && it != previous.end();
        const bool same = seen && key.part != UINT64_MAX && b.instances == 1 &&
                          it->second.instances == 1 && b.packets == it->second.packets;
        unsigned moved = 0, jumps = 0;
        if (same) {
            for (size_t i=0; i<b.positions.size(); ++i) {
                const auto& p = b.positions[i];
                const auto& q = it->second.positions[i];
                const float dx = (p[0]-q[0])*320, dy = (p[1]-q[1])*240;
                const float d2 = dx*dx + dy*dy;
                moved += d2 > .25f;
                jumps += !std::isfinite(d2) || d2 > 32*32;
            }
        }
        if (b.group && same && !jumps) valid[b.group] = 1;
        if (out) *out << std::format("{},{:08X},{},{:08X},{:08X},{:X},{},{},{},{},{},{},{},{}\n",xfb,key.list,key.pass,
                           key.target,key.object,key.part,b.instances,b.packets.size(),b.vertices,int(seen),int(same),
                           b.positions.size(),moved,jumps);
    }
    previous.swap(frame);
    frame.clear();
    batch = nullptr;
    nextGroup = 1;
    return valid;
}
}
