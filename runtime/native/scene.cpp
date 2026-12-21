// SPDX-License-Identifier: GPL-3.0-only
#include "native.h"
#include "runtime/rk5e01/stage.h"

// RK5E01 passes the requested scene in r3. Keep the original scene setter,
// including its null check, return registers and CR update.
extern "C" void func_80057C88(CpuContext*);
extern "C" void KeyRequestScene(CpuContext* cpu) {
    if (auto& launch = key::runtime::stage::Current()) launch->BeforeScene(cpu);
    func_80057C88(cpu);
}
PPC_NATIVE_OVERRIDE_VOID(80057C88, KeyRequestScene, (CpuContext* cpu), (cpu));
