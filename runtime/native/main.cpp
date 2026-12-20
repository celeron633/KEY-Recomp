// SPDX-License-Identifier: GPL-3.0-only
#include "native.h"
#include <iostream>

// Preserve the translated entry and report arrival from the real __start chain.
extern "C" void func_80647640(CpuContext*);
extern "C" void TraceGameMain(CpuContext* ctx) {
    std::cout << "[key] entered main 0x80647640, stack=0x" << std::hex << ctx->gpr[1] << std::dec << std::endl;
    func_80647640(ctx);
}
PPC_NATIVE_OVERRIDE_VOID(80647640, TraceGameMain, (CpuContext* ctx), (ctx));
