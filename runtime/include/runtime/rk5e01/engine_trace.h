// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include <deque>
#include <map>
#include <ostream>

struct CpuContext;
namespace key::runtime {
class EngineTrace {
public:
    EngineTrace(std::ostream* out, bool geometry);
    ~EngineTrace();
    EngineTrace(const EngineTrace&) = delete;
    EngineTrace& operator=(const EngineTrace&) = delete;
    static EngineTrace* Active();
    void SetGeometry(bool enabled);
    bool Enter(const CpuContext& cpu, uint32_t target);
    void Leave();
    void Draw(uint64_t offset, std::span<const uint8_t> packet, const gx::VertexLayout& vat);
    std::span<const gx::MotionVertex> Vertices(std::span<const gx::ScreenVertex> vertices);
    const gx::MotionGroups& Frame(unsigned xfb);

private:
    struct Key {
        uint32_t list{}, pass{}, target{}, object{};
        uint64_t part{};
        auto operator<=>(const Key&) const = default;
    };
    struct Scope { Key key; uint64_t serial{}; };
    struct Batch {
        uint64_t serial{};
        unsigned instances{}, vertices{}, group{};
        std::vector<std::array<uint32_t,8>> packets;
        std::vector<std::array<float,2>> positions;
    };
    void Mark(Scope scope);
    std::deque<std::pair<uint64_t,Scope>> changes;
    std::vector<Scope> stack;
    Scope current{};
    uint64_t serial{};
    std::map<Key,Batch> previous, frame;
    Batch* batch{};
    std::ostream* out;
    bool geometry;
    gx::MotionGroups valid{};
    unsigned nextGroup = 1;
    std::vector<gx::MotionVertex> motion;
};
}
