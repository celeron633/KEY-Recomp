// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_capture.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {
using Burst = std::array<uint8_t, 32>;
constexpr Burst call{0x40,0,0,0,32,0,0,0,32};
std::array<uint8_t, 96> ram;
uint8_t* Resolve(uint32_t address, uint32_t size) {
    return uint64_t(address) + size <= ram.size() ? ram.data() + address : nullptr;
}
const auto discard = [](auto, const auto&) {};
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
template<class F> std::string Failure(F run) {
    try { run(); }
    catch (const std::exception& error) { return error.what(); }
    throw std::runtime_error("Expected failure");
}

void CheckSnapshots() {
    // Read the same nested list twice with different contents.
    ram.fill(0);
    auto inner = call;
    inner[4] = 64;
    std::copy(inner.begin(), inner.end(), ram.begin() + 32);
    std::stringstream capture;
    key::runtime::GxRecorder recorder(capture, Resolve, discard);
    auto burst = call;
    ram[64] = 0x08;
    ram[65] = 0x50;
    for (uint8_t value = 1; value <= 2; ++value) {
        ram[69] = value;
        recorder.Feed(burst);
    }
    recorder.Finish();
    Check(recorder.Processor().Stream().DisplayLists() == 4, "Missing nested list");
    ram.fill(0);
    burst.fill(0);
    std::vector<uint32_t> values;
    const auto stats = key::runtime::ReplayGxCapture(capture, [&](auto packet, const auto& layout) {
        if (packet[0] == 8) values.push_back(layout.low);
    });
    Check(values == std::vector<uint32_t>{1, 2} && stats.cp[0x50] == 2,
          "Replay lost per-read memory contents or command order");
}

void CheckListFailure(Burst burst, std::string_view reason) {
    std::stringstream capture;
    key::runtime::GxRecorder recorder(capture, Resolve, discard);
    const auto error = Failure([&] { recorder.Feed(burst); });
    Check(error.starts_with("GX burst #1: ") && error.ends_with(reason), "Wrong list error");
    const auto size = capture.view().size();
    Failure([&] { recorder.Feed(burst); });
    Check(capture.view().size() == size, "Failed recorder accepted another burst");
    ram.fill(0);
    burst.fill(0);
    Check(Failure([&] { key::runtime::ReplayGxCapture(capture, discard); }) == error,
          "List expansion failure did not recur");
}

void CheckSubmitFailure() {
    std::stringstream capture;
    key::runtime::GxRecorder recorder(capture, Resolve, [](auto, const auto&) {
        throw std::runtime_error("first failure");
    });
    Burst burst{0x48};
    Failure([&] { recorder.Feed(burst); });
    const auto error = Failure([&] {
        key::runtime::ReplayGxCapture(capture, [](auto, const auto&) {
            throw std::runtime_error("different failure");
        });
    });
    Check(error.starts_with("GX replay diverged") && error.ends_with("different failure"),
          "A different error at the same command was treated as a match");
    std::istringstream accepted(capture.str());
    Failure([&] { key::runtime::ReplayGxCapture(accepted, discard); });
    std::istringstream inspect(capture.str());
    unsigned seen=0;
    Check(key::runtime::InspectGxCapture(inspect,[&](auto, const auto&){ ++seen; })=="first failure" &&
          seen==1, "Observer ran past a mid-burst stop");
    auto corrupt = capture.str();
    corrupt.at(corrupt.find("command #1")+9)='2';
    std::istringstream wrong(corrupt);
    Failure([&] { key::runtime::InspectGxCapture(wrong,discard); });
}

void CheckIntegrity() {
    std::stringstream capture;
    key::runtime::GxRecorder recorder(capture, Resolve, discard);
    Burst burst{0x48};
    recorder.Feed(burst);
    recorder.Finish();
    auto reject = [](std::string data) {
        std::istringstream input(data);
        return Failure([&] { key::runtime::ReplayGxCapture(input, discard); });
    };
    auto data = capture.str();
    for (size_t n = 0; n < data.size(); ++n) reject(data.substr(0, n));
    reject(data + "extra");
    data[0] = 'X';
    reject(data);
    // Change only the raw first opcode. The expanded command must disagree.
    data = capture.str();
    data.at(data.find(char(0x48))) = 0;
    Check(reject(data).find("command #1 payload mismatch") != std::string::npos,
          "Replay ignored corrupted raw FIFO");

    std::stringstream partial;
    key::runtime::GxRecorder incomplete(partial, Resolve, discard);
    Failure([&] { incomplete.Feed(std::span(burst).first(31)); });
    burst.back() = 0x08;
    incomplete.Feed(burst);
    Failure([&] { incomplete.Finish(); });
    reject(partial.str());
}
}

int main() {
    try {
        CheckSnapshots();
        ram[63] = 0x61;
        CheckListFailure(call, "Truncated GX command in display list");
        auto invalid = call;
        invalid[4] = 96;
        CheckListFailure(invalid, "GX display list lies outside guest RAM");
        invalid[4] = 33;
        CheckListFailure(invalid, "GX display-list address or size is invalid");
        CheckSubmitFailure();
        CheckIntegrity();
        std::cout << "GX snapshots, list failures and capture integrity passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
