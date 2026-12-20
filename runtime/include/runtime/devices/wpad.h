// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

struct CpuContext;
namespace key::runtime {
void WpadCall(CpuContext* context, uint32_t entry);
}
