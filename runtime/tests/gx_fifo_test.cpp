// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_fifo.h"
#include "runtime/memory.h"
#include "runtime/pos_matrix.h"
#include "runtime/rk5e01/engine_trace.h"
#include "runtime/rk5e01/ultrawide.h"
#include <bit>
#include <cmath>
#include "runtime/rk5e01.h"
#include <sstream>
#include "guest_abi/guest_abi.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "guest_abi/gx_fifo.h"

// Synthetic translated bodies, identical with and without the object observer.
extern "C" void func_8065D3A0(CpuContext* cpu) {
    GX_HLE_FIFO_Write32(0x90000101);
    cpu->gpr[3] = 42;
}
extern "C" void func_807709A0(CpuContext* cpu) { func_8065D3A0(cpu); }
extern "C" void func_800217B8(CpuContext*) { GX_HLE_FIFO_Write32(0x90000102); }
extern "C" void func_8002F130(CpuContext*) { GX_HLE_FIFO_WriteCommand(0x40,32,32); }
extern "C" void func_800548AC(CpuContext* cpu) {
    Memory::Write32(cpu->gpr[4], std::bit_cast<uint32_t>(12.f));
    Memory::Write32(cpu->gpr[6], std::bit_cast<uint32_t>(16.f));
    cpu->gpr[3] = 42;
}
extern "C" void func_80054880(CpuContext* cpu) {
    Memory::Write32(cpu->gpr[4],std::bit_cast<uint32_t>(-8.f));
    Memory::Write32(cpu->gpr[6],std::bit_cast<uint32_t>(16.f));
    cpu->gpr[3] = 43;
}
extern "C" void func_802BB0B4(CpuContext* cpu) { cpu->gpr[3] = 44; }
extern "C" void func_80647C40(CpuContext* cpu) {
    // Point visibility with no object radius, using the scene callback ABI.
    cpu->gpr[3] = std::abs(cpu->fpr[1].d-cpu->fpr[5].d) <= cpu->fpr[3].d &&
                  std::abs(cpu->fpr[2].d-cpu->fpr[6].d) <= cpu->fpr[4].d;
}
extern "C" void func_80021810(CpuContext* cpu) {
    const uint32_t model = cpu->gpr[3];
    Memory::Write32(model+264,std::bit_cast<uint32_t>(-8.8f));
    Memory::Write32(model+268,std::bit_cast<uint32_t>(-4.95f));
    Memory::Write32(model+272,std::bit_cast<uint32_t>(17.6f));
    Memory::Write32(model+276,std::bit_cast<uint32_t>(9.9f));
    cpu->gpr[3] = 45;
}

namespace {
unsigned checks;
std::array<uint8_t, 256> ram;
uint8_t* Resolve(uint32_t address, uint32_t size) {
    return uint64_t(address) + size <= ram.size() ? ram.data() + address : nullptr;
}
void Check(bool value, const char* reason) { ++checks; if (!value) throw std::runtime_error(reason); }
template<class F> void Throws(F fn, const char* reason) {
    bool failed = false;
    try { fn(); } catch (const std::runtime_error&) { failed = true; }
    Check(failed, reason);
}
void Word(key::runtime::GxFifo& fifo, uint32_t offset, uint32_t value) {
    Check(fifo.Write16(0xCC000000 + offset, value), "CP low register accepted");
    Check(fifo.Write16(0xCC000002 + offset, value >> 16), "CP high register accepted");
}
void Setup(key::runtime::GxFifo& fifo) {
    fifo.Reset();
    fifo.SetWritePipeAddress(0x0C008000);
    Word(fifo, 0x20, 32); Word(fifo, 0x24, 96);
    Word(fifo, 0x28, 64); Word(fifo, 0x2C, 32);
    Word(fifo, 0x34, 32); Word(fifo, 0x38, 32);
    Check(fifo.Write32(0xCC00300C, 32) && fifo.Write32(0xCC003010, 96) &&
          fifo.Write32(0xCC003014, 32), "PI FIFO configured");
}

void TestUltrawide() {
    using namespace key::runtime::rk5e01;
    Check(HorizontalScale(0,0) == 1 && HorizontalScale(640,480) == 1 && HorizontalScale(1920,1080) == 1,
          "Native or minimized aspect");
    Check(HorizontalScale(2560,1080) == .75f && HorizontalScale(3440,1440) == 32.f/43 &&
          HorizontalScale(3840,1600) == 20.f/27 && HorizontalScale(5120,1440) == 20.f/27, "Ultrawide limit");
    const float scale = HorizontalScale(1260,540);
    Check(scale == 16.f/21, "21:9 field of view");
    Ultrawide startup{.scale = scale, .boot = true};
    std::array<key::gx::ScreenVertex,4> prompt{{{-1,1},{1,1},{1,-1},{-1,-1}}};
    for (int i=0; i<2; ++i) {
        Check(startup.Project(0x98,64,64,prompt) == 1 && prompt[0].x == -1 && startup.NativeFrame(),
              "Wii Remote prompts must keep native positions");
        startup.NextFrame();
    }
    startup.NextFrame(); // White fade before the first title draw.
    Check(startup.NativeFrame(), "Lost border during boot transition");
    startup.Project(0xA0,854,480,prompt);
    Check(startup.demo && startup.NativeFrame(), "Title did not take over the border");
    startup.NextFrame();
    Check(!startup.NativeFrame(), "Boot border persisted after the title");
    Memory::Init(key::runtime::RamConfig(2*MemoryInline::kPageSize,256));
    CpuContext cpu{};
    const uint32_t stack = 0x80000100;
    const auto bounds = [&](uint32_t lr, float left, float width, int delta = 0) {
        cpu.lr = lr;
        cpu.gpr[1] = stack;
        cpu.gpr[4] = stack+20+delta;
        cpu.gpr[6] = stack+12;
        InvokeIndirectCpu(GetScreenBounds,&cpu);
        Check(cpu.gpr[3] == 42 && Memory::Read32(stack+20+delta) == std::bit_cast<uint32_t>(left) &&
              Memory::Read32(stack+12) == std::bit_cast<uint32_t>(width), "Background camera bounds");
    };
    bounds(0x801664D8,12,16);
    ultrawide = {.scale = scale, .boot = true};
    bounds(0x801664D8,9.5f,21);
    bounds(0x80169B18,9.5f,21);
    Check(!ultrawide.NativeFrame(), "Direct stage launch kept the boot border");
    ultrawide.NextFrame();
    Check(!ultrawide.NativeFrame(), "Boot border returned after the first stage frame");
    bounds(0x80169B18,12,16,4);
    bounds(0x80000000,12,16);
    ultrawide = {scale};
    constexpr uint32_t layer = 0x80000200, file = 0x80000400, header = 0x80000500;
    cpu.gpr[29] = cpu.gpr[17] = layer;
    Memory::Write32(layer+8,file);
    Memory::Write32(layer+276,file);
    Memory::Write32(file+4,header);
    Memory::Write32(header+8,512);
    Memory::Write32(header+16,5);
    for (unsigned at : {16,260}) Memory::Write32(layer+at,std::bit_cast<uint32_t>(11.f));
    for (unsigned at : {56,280}) Memory::Write32(layer+at,std::bit_cast<uint32_t>(32.f));
    bounds(0x801664D8,11,21);
    bounds(0x80169B18,11,21);
    std::array<key::gx::ScreenVertex,6> quad{};
    quad[0].x = quad[0].y = -1;
    quad[2].x = quad[2].y = 1;
    quad[2].stq[0][0] = 4;
    Check(ultrawide.Project(0x80,256,256,quad) == 1 && quad[0].stq[0][0] == -.625f, "Cloth repeat");
    Check(ultrawide.Project(0x98,640,480,quad) == 1 && quad[0].x == -1, "Full-resolution filter");
    auto world = quad;
    world[0].x = 0;
    Check(ultrawide.Project(0x90,0,0,world) == 1 && world[0].x == -.1875f*scale && world[0].y == -1,
          "World shift at left boundary");
    Check(ultrawide.Project(0x80,320,240,quad) == 1 && quad[0].x == -1, "Scene composite");
    Check(ultrawide.Project(0x90,0,0,quad) == scale && quad[0].x == -scale, "Centered HUD with clipping");
    ultrawide = {scale};
    Memory::Write32(layer+260,std::bit_cast<uint32_t>(-51.f));
    bounds(0x80169B18,8,21);
    Check(ultrawide.shift == -.1875f, "World shift at right boundary");
    ultrawide.NextFrame();
    InvokeIndirectCpu(DemoCamera,&cpu);
    bounds(0x801664D8,12,16);
    bounds(0x80169B18,12,16);
    Check(ultrawide.shift == 0, "Scripted camera recentered at map boundary");
    ultrawide = {};
    Check(ultrawide.Project(0x90,0,0,quad) == 1 && quad[0].x == -scale, "Disabled projection");
    Memory::Reset();
}

void TestScreenCopyProjection() {
    using namespace key::runtime::rk5e01;
    // One EFB sample per vertex, plus two independent local texture layers.
    std::array<key::gx::ScreenVertex,4> mesh{{{-1.2f,1},{1.2f,1},{-.5f,-1},{.5f,-1}}};
    for (auto& v : mesh) {
        v.stq[0] = {(v.x+1)*.5f,(1-v.y)*.5f,1};
        v.stq[1] = {.125f,.75f,1};
        v.stq[2] = {.625f,.25f,1};
    }
    // An animated sample offset should survive projection, including Q.
    mesh[3].stq[0] = {1.75f,2,2};
    mesh[2].stq[0][2] = 0; // Direct UV fallback.
    for (float shift : {-.125f,0.f,.125f}) {
        Ultrawide view{16.f/21,shift};
        auto cutout = mesh;
        Check(view.Project(0x98,640,480,cutout) == 1, "World cutout must not use the HUD clip");
        for (size_t i=0; i<mesh.size(); ++i) {
            const auto& v = cutout[i];
            const float offset = i == 3 ? .125f*view.scale : 0;
            const auto& uv = v.stq[0];
            const float u = uv[2] == 0 ? uv[0] : uv[0]/uv[2];
            Check(v.x == (mesh[i].x-shift)*view.scale && v.y == mesh[i].y &&
                  std::abs(u - ((v.x+1)*.5f+offset)) < .00001f &&
                  uv[1] == mesh[i].stq[0][1] && uv[2] == mesh[i].stq[0][2] &&
                  v.stq[1] == mesh[i].stq[1] && v.stq[2] == mesh[i].stq[2], "EFB sample drift or mask distortion");
        }
    }
    Ultrawide view{16.f/21};
    auto grid = mesh;
    for (auto& v : grid) v.stq[1] = v.stq[2] = {};
    view.Project(0x98,640,480,grid);
    Check(grid[0].x == mesh[0].x && grid[0].stq[0] == mesh[0].stq[0], "Water grid projected twice");
    view.demo = true;
    auto original = mesh;
    view.Project(0x98,640,480,original);
    Check(original[0].x == mesh[0].x && original[0].stq == mesh[0].stq, "Demo cutout changed");
    view = {};
    view.Project(0x98,640,480,original);
    Check(original[0].x == mesh[0].x && original[0].stq == mesh[0].stq, "Native cutout changed");
}

void TestWideVisibility() {
    using namespace key::runtime::rk5e01;
    Memory::Init(key::runtime::RamConfig(2*MemoryInline::kPageSize,256));
    constexpr uint32_t sp = 0x80000100, object = 0x80000300, table = 0x80000400;
    CpuContext cpu{};
    cpu.gpr[1] = sp;
    cpu.gpr[4] = sp+20;
    cpu.gpr[5] = sp+16;
    cpu.gpr[6] = sp+8;
    cpu.gpr[7] = sp+12;
    cpu.gpr[8] = 6;
    cpu.gpr[31] = sp+80;
    cpu.fpr[30].d = 2;
    const auto read = [](uint32_t at) { return std::bit_cast<float>(Memory::Read32(at)); };
    const auto enemy = [&](uint32_t caller, float left, float width) {
        cpu.lr = 0x80130E70;
        Memory::Write32(sp+68,caller);
        InvokeIndirectCpu(GetScreenBounds,&cpu);
        Check(cpu.gpr[3] == 42 && read(sp+20) == left && read(sp+8) == width &&
              Memory::Read32(sp+16) == 123 && Memory::Read32(sp+12) == 456, "Enemy distance or vertical bounds");
    };
    Memory::Write32(sp+16,123);
    Memory::Write32(sp+12,456);
    Memory::Write32(sp+80,std::bit_cast<uint32_t>(36.f));
    enemy(0x801310F8,12,16);
    ultrawide = {16.f/21};
    for (unsigned lr : {0x801310F8,0x80131598,0x80131B54,0x80132CB0}) enemy(lr,9.5f,21);
    enemy(0x801315E0,12,16); // Wrong stack slot for the alternate spawn position.
    cpu.gpr[31] = sp+72;
    Memory::Write32(sp+72,std::bit_cast<uint32_t>(36.f));
    enemy(0x801315E0,9.5f,21);
    Memory::Write32(sp+72,std::bit_cast<uint32_t>(30.f));
    enemy(0x801315E0,12,16); // Don't move a pending spawn into zone 0.
    enemy(0x8012BAE4,12,16); // Per-enemy query.
    cpu.gpr[8] = 5;
    enemy(0x80131B54,12,16);
    cpu.gpr[8] = 6;
    ultrawide.positioned = true;
    ultrawide.shift = .1875f;
    ultrawide.NextFrame();
    enemy(0x80131B54,11,21);

    cpu.gpr[6] = sp+12;
    cpu.gpr[7] = sp+8;
    cpu.gpr[25] = object;
    cpu.gpr[30] = sp+56;
    cpu.gpr[31] = sp+96;
    Memory::Write32(object,table);
    Memory::Write32(sp+52,0x8002C0C8);
    Memory::Write32(sp+96,std::bit_cast<uint32_t>(20.f));
    const auto cull = [&](uint32_t parent, float x, float width) {
        cpu.lr = 0x800549A4;
        Memory::Write32(sp+84,parent);
        Memory::Write32(sp+56,std::bit_cast<uint32_t>(x));
        InvokeIndirectCpu(ViewExtents,&cpu);
        Check(cpu.gpr[3] == 43 && read(sp+12) == width && read(sp+56) == x,
              "Object cull extent, caller isolation or position");
    };
    cull(0x8012FCE4,30,24);
    cull(0x8012FD30,10,18);
    cull(0x80000000,30,16);
    Memory::Write32(table+100,0x8004EA14); // Shared handler, including GmkCameraControl.
    cull(0x800518A0,30,16);
    Memory::Write32(table+100,0x800D6EF8);
    cull(0x800518A0,30,24);
    InvokeIndirectCpu(DemoCamera,&cpu);
    Check(cpu.gpr[3] == 44 && ultrawide.demo, "Demo camera body or signal");
    cull(0x800518A0,30,16);
    std::array<key::gx::ScreenVertex,1> point{{{1,0}}};
    Check(ultrawide.Project(0x90,0,0,point) == 1 && point[0].x == 1, "Demo changed native projection");
    std::array<key::gx::ScreenVertex,4> page{{{-1,1},{1,1},{1,-1},{-1,-1}}};
    ultrawide.NextFrame();
    Check(ultrawide.Project(0xA0,854,480,page) == 1 && page[0].x == -1 && ultrawide.demo,
          "Storybook should preserve the entire original frame");
    Check(ultrawide.Project(0x98,128,256,point) == 1 && point[0].x == 1, "Dialogue projection changed");
    ultrawide.NextFrame();
    Check(ultrawide.Project(0x98,69,46,page) == 1 && page[0].x == -1 && ultrawide.demo,
          "Closed curtain before the demo camera");
    ultrawide.NextFrame();
    ultrawide.positioned = true;
    Check(ultrawide.Project(0x98,69,46,page) == 1 && page[0].x == -ultrawide.scale && !ultrawide.demo,
          "Border leaked into gameplay");
    ultrawide.hud = true;
    Check(ultrawide.Project(0x98,69,46,page) == 1 && ultrawide.demo,
          "Closed curtain must hide the next scene during loading");
    ultrawide.NextFrame();
    cull(0x800518A0,30,21);
    Memory::Write32(sp+52,0x800A790C);
    cull(0x800518A0,30,16); // Unrelated caller with the same output slots.
    cpu.lr = 0x80151FD4;
    cpu.gpr[4] = sp+64;
    cpu.gpr[6] = sp+56;
    InvokeIndirectCpu(ViewExtents,&cpu);
    Check(read(sp+64) == -10.5f && read(sp+56) == 21, "Local geometry limits");
    ultrawide = {};
    Memory::Reset();
}

void TestWoolBounds() {
    using namespace key::runtime::rk5e01;
    Memory::Init(key::runtime::RamConfig(2*MemoryInline::kPageSize,256));
    constexpr uint32_t model = 0x80000200;
    CpuContext cpu{};
    const auto visible = [&](double x, double y = 10, uint32_t lr = 0x80648B88) {
        cpu.lr = lr;
        cpu.fpr[1].d = 20;
        cpu.fpr[2].d = 10;
        cpu.fpr[3].d = 8;
        cpu.fpr[4].d = 4.5;
        cpu.fpr[5].d = x;
        cpu.fpr[6].d = y;
        InvokeIndirectCpu(RenderObjectVisible,&cpu);
        return cpu.gpr[3] != 0;
    };
    const auto check = [&](float left, float right, uint32_t lr = 0x800217FC) {
        cpu.gpr[3] = model;
        cpu.lr = lr;
        InvokeIndirectCpu(WoolViewBounds,&cpu);
        const float x = std::bit_cast<float>(Memory::Read32(model+264));
        const float width = std::bit_cast<float>(Memory::Read32(model+272));
        Check(std::abs(x-left) < .0001f && std::abs(x+width-right) < .0001f,
              "Wool part horizontal visibility");
        Check(cpu.gpr[3] == 45 && cpu.lr == lr &&
              Memory::Read32(model+268) == std::bit_cast<uint32_t>(-4.95f) &&
              Memory::Read32(model+276) == std::bit_cast<uint32_t>(9.9f), "Wool callback ABI or vertical bounds");
    };
    check(-8.8f,8.8f);
    Check(!visible(29) && visible(27), "16:9 object visibility");
    ultrawide = {16.f/21};
    Check(visible(10) && visible(30) && !visible(9) && !visible(31) && !visible(30,15) &&
          !visible(30,10,0x80648BA8), "Scene object extent or unrelated caller changed");
    check(-8.8f,8.8f,0x800217F4);
    check(-11.55f,11.55f);
    check(-11.55f,11.55f); // Rebuild from the original projection each update.
    ultrawide.positioned = true;
    ultrawide.shift = .1875f;
    check(-10.05f,13.05f);
    Check(!visible(10) && visible(31), "Shifted object visibility at left boundary");
    ultrawide.NextFrame();
    check(-10.05f,13.05f);
    Check(!visible(10) && visible(31), "Object and part bounds use different frames");
    ultrawide.positioned = true;
    ultrawide.shift = -.1875f;
    check(-13.05f,10.05f);
    Check(visible(9) && !visible(30), "Shifted object visibility at right boundary");
    ultrawide.demo = true;
    check(-8.8f,8.8f);
    Check(!visible(29), "Wide object visibility leaked into a demo");
    ultrawide = {};
    Memory::Reset();
}

void TestEngineTrace() {
    using namespace key::runtime;
    constexpr auto page = MemoryInline::kPageSize;
    Memory::Init(RamConfig(2*page,256));
    Memory::Write32(0x80000000 + page-4, 0x00010002);
    Memory::Write16(0x80000000 + page, 3);
    auto& fifo = GraphicsFifo();
    std::ostringstream csv;
    auto run = [&](EngineTrace* trace) {
        Setup(fifo);
        CpuContext cpu{};
        std::vector<uint8_t> bytes;
        std::array<uint8_t,32> list{0x90,0,1,3};
        unsigned frame = 0;
        key::gx::GxStream stream([&](auto packet) {
            if (!trace || packet[0] != 0x90) return;
            trace->Draw(stream.FifoOffset(),packet,{});
            const bool jump = frame == 3 && packet[3] == 3;
            const key::gx::ScreenVertex v{jump ? .5f : frame * .01f,frame * -.02f};
            const auto motion = trace->Vertices({&v,1});
            if (frame == 1 || packet[3] == 4) Check(motion.empty(), "Missing history emitted motion");
            if (frame == 2 && packet[3] == 2)
                Check(motion.size() == 1 && motion[0].group == 3 && motion[0].du == -.005f &&
                      motion[0].dv == -.01f, "Current-to-previous UV");
        }, [](auto) { return 1u; }, [&](auto,auto) { return std::span(list); });
        fifo.Configure(Resolve,[&](auto burst) {
            bytes.insert(bytes.end(),burst.begin(),burst.end());
            stream.Feed(burst);
        });
        const std::array<uint8_t,32> padding{};
        for (frame=1; frame<=3; ++frame) {
            fifo.Write16(0xCC000002,16); // Delay both bursts until all scopes have ended.
            fifo.Gather(std::span(padding).first(31));
            cpu.lr = 0x8002DC0C;
            cpu.gpr[25] = 8;
            cpu.gpr[3] = 0x100;
            cpu.gpr[4] = 7;
            InvokeIndirectCpu(rk5e01::CustomG3dProc,&cpu);
            Check(cpu.gpr[3] == 42, "Observer changed guest return");
            cpu.lr = 0x8002DC24;
            cpu.gpr[3] = 8;
            cpu.gpr[4] = 0x200;
            cpu.gpr[5] = 0x80000000 + page-10;
            InvokeIndirectCpu(rk5e01::SortedMesh,&cpu);
            cpu.lr = 0x8002DC3C;
            cpu.gpr[3] = 0x300;
            cpu.gpr[4] = 5;
            InvokeIndirectCpu(rk5e01::SortedModel,&cpu);
            if (frame == 3) InvokeIndirectCpu(rk5e01::SortedModel,&cpu);
            cpu.lr = 0x8076D05C;
            cpu.gpr[28] = 9;
            cpu.gpr[3] = 0x400;
            cpu.gpr[4] = 6;
            InvokeIndirectCpu(rk5e01::ModelG3dProc,&cpu);
            GX_HLE_FIFO_Write32(0x90000104);
            fifo.Gather(std::span(padding).first(frame == 3 ? 4 : 8));
            Check(fifo.LinkedWriteOffset() == frame*64, "Queued trace offset");
            fifo.Write16(0xCC000002,17);
            if (trace) {
                const auto& valid = trace->Frame(frame);
                Check(!valid[0] && valid[1] == (frame > 1) && valid[2] == (frame == 2) &&
                      valid[3] == (frame == 2), "First frame, jump or duplicate key motion");
            }
        }
        return bytes;
    };
    const auto reference = run(nullptr);
    {
        EngineTrace trace(&csv,true);
        Check(reference.size() == 192 && run(&trace) == reference, "Tracing changed FIFO");
    }
    Check(!EngineTrace::Active(), "Leaked trace");
    const auto rows = csv.str();
    for (auto expected : {"2,00000008,7,8065D3A0,00000100,0,1,1,1,1,1,1,1,0\n",
                          "2,00000008,7,8002F130,00000200,100020003,1,1,1,1,1,1,1,0\n",
                          "2,00000009,6,807709A0,00000400,0,1,1,1,1,1,1,1,0\n",
                          "3,00000008,7,800217B8,00000300,5,2,2,2,1,0,2,0,0\n",
                          "2,00000000,0,00000000,00000000,0,0,1,1,0,0,1,0,0\n"})
        Check(rows.find(expected) != std::string::npos, "Engine ownership, list, history or duplicate");
    fifo.Reset();
    Memory::Reset();
}

void ReferenceMatrix(CpuContext* cpu) {
    const uint32_t cmd = (cpu->gpr[4] << 2) | 0xB0000;
    GX_HLE_FIFO_Write8(0x10);
    GX_HLE_FIFO_Write32(cmd);
    double pairs[6];
    for (unsigned i=0; i<6; ++i)
        pairs[i] = PPC_PsqLKnownInline<0,0,0>(cpu, cpu->gpr[3] + 8*i);
    for (auto pair : pairs) PPC_PsqStKnownInline<0,0,0>(cpu, 0xCC008000, pair);
    cpu->gpr[0] = cmd;
    cpu->gpr[4] = 0xCC008000;
    cpu->gpr[5] = 0xCC010000;
    for (unsigned i=0; i<6; ++i) cpu->fpr[5-i].d = pairs[i];
}

void TestPositionMatrix() {
    using namespace key::runtime;
    constexpr uint32_t page = MemoryInline::kPageSize;
    Memory::Init(RamConfig(2*page, 256));
    auto& fifo = GraphicsFifo();
    const auto run = [&](unsigned prefix, uint32_t source, bool fast) {
        Setup(fifo);
        CpuContext cpu{};
        cpu.gpr[3] = source;
        cpu.gpr[4] = 9;
        const uint32_t bits[]{0x3F800000,0x80000000,1,0x80000001,0x7F800001,0xFFC000FF,
                              0x7F800000,0xFF800000,0x40000000,0x40400000,0x3F000000,0};
        for (unsigned i=0; i<12; ++i) Memory::Write32(source+4*i, bits[i]);
        std::vector<uint8_t> result;
        fifo.Configure(Resolve, [&](auto burst) {
            if (result.empty()) {
                Check(cpu.gpr[4] == 9 && cpu.fpr[5].raw == 0, "Matrix registers committed before burst");
                DeferRamWrite((source & 0x3FFFFFFF) + 36, 4, [](auto bytes) {
                    std::ranges::fill(bytes, 0x42);
                });
            }
            result.insert(result.end(), burst.begin(), burst.end());
        });
        fifo.Write16(0xCC000002, 17);
        std::array<uint8_t,32> pad{};
        fifo.Gather(std::span(pad).first(prefix));
        if (fast) Check(TryLoadPositionMatrix(&cpu), "Matrix unexpectedly fell back");
        else ReferenceMatrix(&cpu);
        fifo.Gather(std::span(pad).first((32 - (prefix+53)%32)%32));
        Check(fifo.ConsumedBursts() == result.size()/32 && !fifo.Distance(), "Matrix ring state");
        Check(cpu.gpr[0] == 0xB0024 && cpu.gpr[3] == source &&
              cpu.gpr[4] == 0xCC008000 && cpu.gpr[5] == 0xCC010000, "Matrix GPR state");
        for (unsigned i=0; i<6; ++i) {
            const auto raw = cpu.fpr[i].raw;
            for (unsigned j=0; j<8; ++j) result.push_back(raw >> (8*j));
        }
        fifo.Reset();
        return result;
    };
    for (const uint32_t at : {0x80000001u, 0xC0000000u + page - 7, 0x10000008u})
        for (unsigned n=0; n<32; ++n)
            Check(run(n,at,false) == run(n,at,true), "Matrix FIFO bytes, callback ordering or FPRs");
    CpuContext cpu{};
    cpu.gqr[0] = 1;
    Check(!TryLoadPositionMatrix(&cpu), "Quantized matrix accepted");
    cpu.gqr[0] = 0;
    cpu.gpr[3] = 2*page-47;
    Check(!TryLoadPositionMatrix(&cpu), "Short matrix source accepted");
    Memory::Reset();
}
}
int main() {
    try {
        TestPositionMatrix();
        TestUltrawide();
        TestScreenCopyProjection();
        TestWideVisibility();
        TestWoolBounds();
        TestEngineTrace();
        key::runtime::GxFifo fifo;
        uint16_t half = 0; uint32_t word = 0;
        Check(fifo.WritePipeAddress() == 0, "write-pipe address resets");
        Throws([&] { const uint8_t byte = 0; fifo.Gather({&byte, 1}); }, "gather requires configured SPR 921");
        Throws([&] { fifo.SetWritePipeAddress(0x12340000); }, "unsupported write-pipe address fails explicitly");
        fifo.SetWritePipeAddress(0x0C008001);
        Check(fifo.WritePipeAddress() == 0x0C008000, "read-only BNE bit cannot be set by writing WPAR");
        key::runtime::PixelEngine pe;
        Check(pe.Read16(0xCC00100A, half) && half == 0 && !pe.TokenInterrupt() && !pe.FinishInterrupt(), "PE reset masks both interrupts");
        pe.SetToken(0xABCD, true); pe.Finish();
        Check(!pe.TokenInterrupt() && !pe.FinishInterrupt(), "PE events retain pending state while masked");
        pe.Write16(0xCC00100A, 3);
        Check(pe.TokenInterrupt() && pe.FinishInterrupt() && pe.Read16(0xCC00100E, half) && half == 0xABCD, "PE enable exposes pending events and token");
        pe.SetToken(0x2345, false);
        Check(pe.TokenInterrupt(), "non-interrupting token does not clear an earlier pending event");
        pe.Write16(0xCC00100A, 7);
        Check(!pe.TokenInterrupt() && pe.FinishInterrupt() && pe.Read16(0xCC00100A, half) && half == 3, "token ACK preserves finish and clears write-only bit");
        pe.Write16(0xCC00100A, 11);
        Check(!pe.FinishInterrupt(), "finish ACK clears its own event");
        Check(pe.Write16(0xCC001004, 0x1234) && pe.Read16(0xCC001004, half) && half == 0x1234, "PE access configuration retained");
        Check(!pe.Write16(0xCC00100E, 0) && !pe.Read16(0xCC001010, half) && !pe.Read16(0xCC001018, half), "PE token writes and renderer-dependent queries rejected");
        Check(fifo.Status() == 12 && !fifo.Interrupt(), "reset is idle without interrupts");
        Check(!fifo.Write16(0xCC000000, 0) && !fifo.Read16(0xCC000008, half) &&
              !fifo.Write16(0xCC000021, 1) && !fifo.Read32(0xCC003018, word), "unsupported MMIO rejected");
        Word(fifo, 0x20, 0xFFFFFFFF);
        Check(fifo.Base() == 0x1FFFFFE0, "CP Wii physical address and alignment mask");
        Check(fifo.Write32(0xCC00300C, 0xFFFFFFFF) && fifo.Read32(0xCC00300C, word) &&
              word == 0x1FFFFFE0, "PI uses the same address mask");
        Check(fifo.Write16(0xCC000002, 0xFFC0) && fifo.Control() == 0, "reserved control bits masked");
        Setup(fifo);
        std::vector<uint8_t> received;
        fifo.Configure(Resolve, [&](auto bytes) { received.insert(received.end(), bytes.begin(), bytes.end()); });
        fifo.Write16(0xCC000002, 0x19);
        Check(fifo.Interrupt() && (fifo.Status() & 2), "empty FIFO under low watermark asserts enabled PI source");
        std::array<uint8_t, 128> data;
        for (unsigned i = 0; i < data.size(); ++i) data[i] = i;
        fifo.Gather(std::span(data).first(31));
        Check(fifo.Bursts() == 0 && received.empty(), "partial gather does not reach GPU");
        Check(fifo.WritePipeAddress() == 0x0C008000, "partial gather is not an outstanding bus transfer");
        fifo.Gather(std::span(data).subspan(31));
        Check(fifo.Bursts() == 4 && fifo.ConsumedBursts() == 4 && fifo.Distance() == 0 &&
              std::equal(data.begin(), data.end(), received.begin(), received.end()), "ordered bursts survive CPU and GPU ring wrap");
        Check(fifo.Read32(0xCC003014, word) && word == 64 &&
              std::equal(data.begin() + 96, data.end(), ram.begin() + 32), "ring memory and write pointer wrap at inclusive end");

        Setup(fifo); fifo.Configure(Resolve); fifo.Write16(0xCC000002, 16);
        fifo.Gather(std::span(data).first(96));
        Check(fifo.Distance() == 96 && (fifo.Status() & 1) && !fifo.Interrupt(), "disabled reader retains data and overflow level");
        Throws([&] { fifo.Gather(std::span(data).first(32)); }, "full FIFO never silently overwrites unread data");
        Check(fifo.Distance() == 96 && fifo.Bursts() == 3, "failed overflow preserves queue");
        Throws([&] { fifo.Write16(0xCC000002, 21); }, "enabling reader without consumer stops explicitly");
        Check(fifo.Distance() == 96 && fifo.ConsumedBursts() == 0 && fifo.Interrupt(), "unhandled commands are not reported consumed");

        Setup(fifo); fifo.Configure(Resolve, [](auto) {});
        Word(fifo, 0x3C, 32); fifo.Write16(0xCC000002, 0x33);
        fifo.Gather(std::span(data).first(32));
        Check(fifo.Distance() == 32 && fifo.Interrupt() && (fifo.Status() & 16), "breakpoint stops before consumption and asserts interrupt");
        fifo.Write16(0xCC000002, 0x11);
        Check(fifo.Distance() == 0 && !fifo.Interrupt(), "disabling breakpoint resumes queued data");
        fifo.Write16(0xCC000004, 3);
        Check(fifo.Read16(0xCC000004, half) && half == 0, "clear strobe reads zero");

        Setup(fifo); fifo.Configure(Resolve); fifo.Write16(0xCC000002, 0);
        fifo.Gather(std::span(data).first(32));
        Check(fifo.Bursts() == 1 && fifo.Distance() == 0, "unlinked CPU FIFO only writes RAM");
        Setup(fifo); fifo.Configure(Resolve); fifo.Write16(0xCC000002, 16);
        fifo.Write32(0xCC003014, 0x100);
        Throws([&] { fifo.Gather(std::span(data).first(32)); }, "out-of-ring pointer rejected");
        Setup(fifo); fifo.Configure(Resolve); fifo.Write16(0xCC000002, 16);
        fifo.Write32(0xCC003014, 64);
        Throws([&] { fifo.Gather(std::span(data).first(32)); }, "linked pointer mismatch rejected");

        auto& exported = key::runtime::GraphicsFifo(); Setup(exported);
        received.clear(); exported.Configure(Resolve, [&](auto bytes) { received.insert(received.end(), bytes.begin(), bytes.end()); });
        exported.Write16(0xCC000002, 17);
        GX_HLE_FIFO_Write8(0x61); GX_HLE_FIFO_Write32(0x12345678);
        GX_HLE_FIFO_Write16(0xABCD); GX_HLE_FIFO_WriteFloat(1.0f);
        std::array<uint8_t, 21> padding{}; GX_HLE_FIFO_WriteBurst(padding.data(), padding.size());
        const std::array<uint8_t, 11> expected{0x61,0x12,0x34,0x56,0x78,0xAB,0xCD,0x3F,0x80,0,0};
        Check(received.size() == 32 && std::equal(expected.begin(), expected.end(), received.begin()), "all generated FIFO exports preserve big-endian bytes");
        received.clear();
        GX_HLE_FIFO_WriteCommand(0x40, 0x81234567, 0x100);
        const std::array<uint8_t, 23> commandPadding{};
        GX_HLE_FIFO_WriteBurst(commandPadding.data(), commandPadding.size());
        const std::array<uint8_t, 9> command{0x40,0x81,0x23,0x45,0x67,0,0,1,0};
        Check(received.size() == 32 && std::equal(command.begin(), command.end(), received.begin()),
              "a combined list call reaches the runtime FIFO in big-endian order");
        exported.Reset();
        Check(exported.Bursts() == 0 && exported.Distance() == 0 && exported.Control() == 0, "reset clears transport");
        std::cout << checks << " GX FIFO checks passed\n";
    } catch (const std::exception& e) { std::cerr << "check " << checks << ": " << e.what() << '\n'; return 1; }
}
