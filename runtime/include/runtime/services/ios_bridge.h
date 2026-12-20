// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/services/ios_service.h"
struct CpuContext;
namespace key::runtime {
IosServices& Ios();
void DrainIosCompletions(CpuContext* caller);
uint64_t CompletedIosCallbacks();
}
