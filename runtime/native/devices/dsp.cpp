// SPDX-License-Identifier: GPL-3.0-only
// Preserve the original task upload; deliver its IRQ at a complete CPU boundary.
#include "native.h"
#include "runtime/rk5e01.h"
#include "runtime/threading/scheduler.h"
#include "runtime/devices/interrupts.h"
#include <stdexcept>

// Explicitly compiled original body, excluded from normal base dispatch by this
// override. Calling its symbol avoids recursively dispatching this wrapper.
extern "C" void func_80684770(CpuContext* ctx);
extern "C" void KirbyDspBootTask(CpuContext* ctx) {
    const auto resume = ctx->lr;
    func_80684770(ctx);
    // The caller busy-waits for the original DSP handler's init callback.
    // MMIO helpers cannot deliver it: translated registers may still be local.
    for (unsigned i = 0; i < 16 && key::runtime::Interrupts().Dsp().Interrupt(); ++i) {
        if (!key::runtime::DispatchInterrupt(*ctx, Memory::Read32(0x800000D4), resume)) break;
    }
}

static_assert(key::runtime::rk5e01::DspBootTask == 0x80684770);
PPC_NATIVE_OVERRIDE_VOID(80684770, KirbyDspBootTask, (CpuContext* ctx), (ctx));
