// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/gx_fifo.h"
#include "gx/command_processor.h"
#include <iosfwd>
#include <string>

namespace key::runtime {
// One recording starts with a fresh CP. Keep the binary stream alive until
// Finish() or the first failed Feed(). Connect Feed directly to GxFifo::Configure.
class GxRecorder {
public:
    GxRecorder(std::ostream& output, GxFifo::Resolver resolve, gx::CommandProcessor::Sink sink);
    void Feed(std::span<const uint8_t> burst);
    void Finish();
    const gx::CommandProcessor& Processor() const { return processor_; }
private:
    std::ostream& output_;
    uint64_t bursts_ = 0, commands_ = 0;
    bool closed_ = false;
    gx::CommandProcessor processor_;
};

// Decodes the original bursts with recorded reads and checks every expanded
// packet before submission. A reproduced failure throws with its FIFO location.
gx::Counters ReplayGxCapture(std::istream& input, gx::CommandProcessor::Sink sink);

// Validate the same stream for an observer that does not run the original
// renderer. Return the recorded sink stop reason, or empty on a clean end.
std::string InspectGxCapture(std::istream& input, gx::CommandProcessor::Sink observer);
}
