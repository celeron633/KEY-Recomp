// SPDX-License-Identifier: GPL-3.0-only
#include "native.h"
#include "runtime/pos_matrix.h"
#include "runtime/rk5e01.h"

extern "C" void func_8068BD70(CpuContext*);
extern "C" void KeyGXLoadPosMtxImm(CpuContext* cpu) {
    if (!key::runtime::TryLoadPositionMatrix(cpu)) func_8068BD70(cpu);
}

static_assert(key::runtime::rk5e01::GXLoadPosMtxImm == 0x8068BD70);
PPC_NATIVE_OVERRIDE_VOID(8068BD70, KeyGXLoadPosMtxImm, (CpuContext* cpu), (cpu));
