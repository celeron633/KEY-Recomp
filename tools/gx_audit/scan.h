// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx_audit/audit.h"
#include <iosfwd>

namespace key::gx::audit {
using Bytes = std::span<const uint8_t>;
void ScanDol(Report& report, Bytes dol, std::istream& symbols);
void ScanResource(Report& report, Bytes bytes, const std::string& path);
void ScanCapture(Report& report, std::istream& input);
}
