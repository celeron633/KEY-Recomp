// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace key::runtime {
class AudioOutput {
public:
    AudioOutput() = default;
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    ~AudioOutput();
    void Open();
    void Volume(int percent);
    void Push(const std::array<int16_t,16>& block);
    void Report() const;
private:
    void Close();
    void Failed(long error);
    IXAudio2* engine_{};
    IXAudio2MasteringVoice* master_{};
    IXAudio2SourceVoice* source_{};
    bool com_{}, playing_{};
    // 10 ms per buffer. Keep one slot exclusively for assembling the next buffer.
    std::array<std::array<int16_t,640>,9> buffers_{};
    unsigned slot_{}, used_{};
    uint64_t blocks_{}, nonzero_{}, dropped_{}, underruns_{};
    int peak_{};
};
}
