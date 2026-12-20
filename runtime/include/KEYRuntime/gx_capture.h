// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "KEYRuntime/gx_fifo.h"
#include "KEYGX/command_processor.h"
#include <iosfwd>

namespace KEYRuntime {
// One recording starts with a fresh CP. Keep the binary stream alive until
// Finish() or the first failed Feed(). Connect Feed directly to GxFifo::Configure.
class GxRecorder {
public:
    GxRecorder(std::ostream& output, GxFifo::Resolver resolve, KEYGX::CommandProcessor::Sink sink);
    void Feed(std::span<const uint8_t> burst);
    void Finish();
    const KEYGX::CommandProcessor& Processor() const { return processor_; }
private:
    std::ostream& output_;
    uint64_t bursts_ = 0, commands_ = 0;
    bool closed_ = false;
    KEYGX::CommandProcessor processor_;
};

// Decodes the original bursts with recorded reads and checks every expanded
// packet before submission. A reproduced failure throws with its FIFO location.
KEYGX::Counters ReplayGxCapture(std::istream& input, KEYGX::CommandProcessor::Sink sink);
}
