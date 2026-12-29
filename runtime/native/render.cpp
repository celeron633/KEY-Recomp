// SPDX-License-Identifier: GPL-3.0-only
#include "native.h"
#include "runtime/rk5e01.h"
#include "runtime/rk5e01/engine_trace.h"

namespace {
using namespace key::runtime;
struct DrawScope {
    EngineTrace* trace = EngineTrace::Active();
    DrawScope(CpuContext* cpu, uint32_t target) {
        if (trace && !trace->Enter(*cpu,target)) trace = nullptr;
    }
    ~DrawScope() { if (trace) trace->Leave(); }
};
}

// Preserve the original translated bodies, including all GX state changes.
extern "C" void func_8065D3A0(CpuContext*);
extern "C" void KeyCustomG3dProc(CpuContext* cpu) {
    DrawScope scope(cpu, key::runtime::rk5e01::CustomG3dProc);
    func_8065D3A0(cpu);
}
PPC_NATIVE_OVERRIDE_VOID(8065D3A0, KeyCustomG3dProc, (CpuContext* cpu), (cpu));

extern "C" void func_800217B8(CpuContext*);
extern "C" void KeySortedModel(CpuContext* cpu) {
    DrawScope scope(cpu, key::runtime::rk5e01::SortedModel);
    func_800217B8(cpu);
}
PPC_NATIVE_OVERRIDE_VOID(800217B8, KeySortedModel, (CpuContext* cpu), (cpu));

extern "C" void func_8002F130(CpuContext*);
extern "C" void KeySortedMesh(CpuContext* cpu) {
    DrawScope scope(cpu, key::runtime::rk5e01::SortedMesh);
    func_8002F130(cpu);
}
PPC_NATIVE_OVERRIDE_VOID(8002F130, KeySortedMesh, (CpuContext* cpu), (cpu));

extern "C" void func_807709A0(CpuContext*);
extern "C" void KeyModelG3dProc(CpuContext* cpu) {
    DrawScope scope(cpu, key::runtime::rk5e01::ModelG3dProc);
    func_807709A0(cpu);
}
PPC_NATIVE_OVERRIDE_VOID(807709A0, KeyModelG3dProc, (CpuContext* cpu), (cpu));
