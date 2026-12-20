// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "guest_abi/guest_abi.h"

// The native-index scanner and the runtime register the same full-context
// boundaries. Addresses are already for RK5E01, without any region remap.
#define PPC_NATIVE_OVERRIDE_VOID(addressHex, fn, parameters, args)                     \
    static const bool registered_##fn = [] {                                          \
        TranslatedFunctionRegistry::Register({.address = 0x##addressHex##u,           \
            .name = #fn, .entryPoint = reinterpret_cast<void*>(&fn),                   \
            .rawCpuInvoker = &fn, .kind = FunctionKind::Native});                      \
        return true;                                                                   \
    }()
