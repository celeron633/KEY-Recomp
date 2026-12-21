// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_capture.h"
#include <algorithm>
#include <format>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace key::runtime {
namespace {
using Bytes = std::span<const uint8_t>;
using Sink = gx::CommandProcessor::Sink;
constexpr uint8_t Header[]{'K','E','Y','F','I','F','O',1};

// Interleaved records, big endian. B = burst, M = memory read, C = expanded
// command, E/F = end/failure. Read sizes always come from the bounded decoder.
std::array<uint8_t, 4> Word(uint32_t value) {
    return {uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value)};
}
void Write(std::ostream& out, Bytes bytes) {
    if (!out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()))
        throw std::runtime_error("Cannot write GX capture");
}
void End(std::ostream& out, char tag, const char* reason = "") {
    out.put(tag).write(reason, std::char_traits<char>::length(reason));
    if (!out.flush()) throw std::runtime_error("Cannot finish GX capture");
}
void Read(std::istream& in, std::span<uint8_t> bytes) {
    if (!in.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
        throw std::runtime_error("Truncated GX capture");
}
uint32_t ReadWord(std::istream& in) {
    std::array<uint8_t, 4> bytes;
    Read(in, bytes);
    return gx::GxBig32(bytes.data());
}
void CheckEnd(std::istream& in) {
    if (in.peek() != std::istream::traits_type::eof() || in.bad())
        throw std::runtime_error("Invalid GX capture trailer");
}
bool MatchesFailure(std::istream& in, std::string_view reason) {
    if (in.get() != 'F') return false;
    for (unsigned char byte : reason)
        if (in.get() != byte) return false;
    return true;
}
void Submit(const Sink& sink, Bytes packet, const gx::VertexLayout& layout, uint64_t command) {
    try {
        sink(packet, layout);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::format("command #{} opcode 0x{:02X}: {}", command, packet[0], error.what()));
    }
}
void ProcessBurst(gx::CommandProcessor& cp, Bytes bytes, uint64_t burst) {
    try {
        cp.Feed(bytes);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::format("GX burst #{}: {}", burst, error.what()));
    }
}
}

GxRecorder::GxRecorder(std::ostream& output, GxFifo::Resolver resolve, Sink sink)
    : output_(output),
      processor_([this, resolve](uint32_t address, uint32_t size) -> Bytes {
          const auto* data = resolve ? resolve(address, size) : nullptr;
          output_.put('M');
          Write(output_, Word(address));
          Write(output_, Word(size));
          Write(output_, Word(data ? size : 0));
          if (!data) return {};
          Write(output_, {data, size});
          return {data, size};
      }, [this, sink](Bytes packet, const auto& layout) {
          ++commands_;
          output_.put('C');
          Write(output_, Word(uint32_t(commands_ >> 32)));
          Write(output_, Word(uint32_t(commands_)));
          Write(output_, Word(uint32_t(packet.size())));
          Write(output_, packet);
          Submit(sink, packet, layout, commands_);
      }) {
    if (!sink) throw std::invalid_argument("Missing GX capture sink");
    Write(output_, Header);
}

void GxRecorder::Feed(Bytes burst) {
    if (closed_) throw std::logic_error("GX recording already ended");
    if (burst.size() != 32) throw std::invalid_argument("Expected one 32-byte GX burst");
    // A partial write or a failed CP cannot be resumed.
    closed_ = true;
    output_.put('B');
    Write(output_, burst);
    try {
        ProcessBurst(processor_, burst, ++bursts_);
    } catch (const std::exception& error) {
        if (output_) End(output_, 'F', error.what());
        throw;
    }
    closed_ = false;
}

void GxRecorder::Finish() {
    if (closed_) throw std::logic_error("GX recording already ended");
    if (processor_.Stream().PendingBytes()) throw std::runtime_error("Incomplete GX command at end of capture");
    closed_ = true;
    End(output_, 'E');
}

namespace {
struct RecordedStop {};
gx::Counters Replay(std::istream& input, Sink sink, std::string* stop) {
    if (!sink) throw std::invalid_argument("Missing GX replay sink");
    std::array<uint8_t, sizeof(Header)> header;
    Read(input, header);
    if (!std::ranges::equal(header, Header)) throw std::runtime_error("Unknown GX capture format");

    uint64_t bursts = 0, commands = 0;
    std::vector<uint8_t> snapshot, recorded;
    gx::CommandProcessor processor([&](uint32_t address, uint32_t size) -> Bytes {
        if (input.get() != 'M' || ReadWord(input) != address || ReadWord(input) != size)
            throw std::runtime_error("GX capture memory request mismatch");
        const auto length = ReadWord(input);
        if (!length) return {};
        if (length != size) throw std::runtime_error("Invalid GX snapshot length");
        snapshot.resize(size);
        Read(input, snapshot);
        return snapshot;
    }, [&](Bytes packet, const auto& layout) {
        ++commands;
        if (input.get() != 'C' || ReadWord(input) != (commands >> 32) ||
            ReadWord(input) != uint32_t(commands) || ReadWord(input) != packet.size())
            throw std::runtime_error(std::format("GX capture command #{} header mismatch", commands));
        recorded.resize(packet.size());
        Read(input, recorded);
        if (!std::ranges::equal(recorded, packet))
            throw std::runtime_error(std::format("GX capture command #{} payload mismatch", commands));
        Submit(sink, packet, layout, commands);
        if (stop && input.peek()=='F') {
            // A sink failure can interrupt a burst with more packets in it.
            // Only stop after checking the final C record and its exact location.
            const auto prefix = std::format("GX burst #{}: command #{} opcode 0x{:02X}: ",
                                            bursts,commands,packet[0]);
            if (!MatchesFailure(input,prefix)) throw std::runtime_error("Invalid GX sink stop location");
            char c;
            while (input.get(c)) {
                if (stop->size()>=4096) throw std::runtime_error("Oversized GX sink stop");
                stop->push_back(c);
            }
            if (input.bad() || stop->empty()) throw std::runtime_error("Invalid GX sink stop");
            throw RecordedStop{};
        }
    });

    for (;;) {
        const int tag = input.get();
        if (tag == 'E') {
            CheckEnd(input);
            if (processor.Stream().PendingBytes()) throw std::runtime_error("Incomplete GX replay");
            return processor.Stats();
        }
        if (tag == 'F') throw std::runtime_error("Recorded GX failure did not recur");
        if (tag != 'B') throw std::runtime_error("Expected GX burst or capture end");
        std::array<uint8_t, 32> bytes;
        Read(input, bytes);
        try {
            ProcessBurst(processor, bytes, ++bursts);
        } catch (const std::exception& error) {
            if (!MatchesFailure(input, error.what()))
                throw std::runtime_error(std::format("GX replay diverged at {}", error.what()));
            CheckEnd(input);
            throw;
        }
    }
}

}

gx::Counters ReplayGxCapture(std::istream& input, Sink sink) {
    return Replay(input,std::move(sink),nullptr);
}

std::string InspectGxCapture(std::istream& input, Sink observer) {
    std::string reason;
    try { Replay(input,std::move(observer),&reason); }
    catch (const RecordedStop&) {}
    return reason;
}
}
