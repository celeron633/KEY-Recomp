// SPDX-License-Identifier: GPL-3.0-only
#include "audio_output.h"
#define NOMINMAX
#include <windows.h>
#include <xaudio2.h>
#include <algorithm>
#include <cstdlib>
#include <format>
#include <iostream>

namespace key::runtime {
AudioOutput::~AudioOutput() { Close(); }

void AudioOutput::Close() {
    if (source_) source_->DestroyVoice();
    if (master_) master_->DestroyVoice();
    if (engine_) engine_->Release();
    if (com_) CoUninitialize();
    source_ = nullptr;
    master_ = nullptr;
    engine_ = nullptr;
    com_ = playing_ = false;
}

void AudioOutput::Failed(long error) {
    Close();
    std::cerr << std::format("[key] XAudio2 failure 0x{:08X}, continuing muted\n", uint32_t(error));
}

void AudioOutput::Open() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_ = SUCCEEDED(hr);
    if (!com_ && hr != RPC_E_CHANGED_MODE) return Failed(hr);
    hr = XAudio2Create(&engine_, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) return Failed(hr);
    hr = engine_->CreateMasteringVoice(&master_);
    if (FAILED(hr)) return Failed(hr);
    const WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 32000, 128000, 4, 16, 0};
    hr = engine_->CreateSourceVoice(&source_, &format);
    if (FAILED(hr)) return Failed(hr);
}

void AudioOutput::Volume(int percent) {
    if (!master_) return;
    const auto hr = master_->SetVolume(percent / 100.f);
    if (FAILED(hr)) Failed(hr);
}

void AudioOutput::Push(const std::array<int16_t,16>& block) {
    ++blocks_;
    int peak = 0;
    for (auto sample : block) peak = std::max(peak, std::abs(int(sample)));
    peak_ = std::max(peak_, peak);
    if (peak) ++nonzero_;
    if (!source_) return;

    auto& pcm = buffers_[slot_];
    std::copy(block.begin(), block.end(), pcm.begin()+used_);
    used_ += block.size();
    if (used_ != pcm.size()) return;
    used_ = 0;

    XAUDIO2_VOICE_STATE state{};
    source_->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    // XAudio2 borrows each submitted pointer until it leaves the FIFO. Never
    // wait on playback on the guest thread, even during a long catch-up burst.
    if (state.BuffersQueued >= buffers_.size()-1) {
        ++dropped_;
        return;
    }
    if (playing_ && !state.BuffersQueued) {
        ++underruns_;
        const auto hr = source_->Stop();
        if (FAILED(hr)) return Failed(hr);
        playing_ = false;
    }
    XAUDIO2_BUFFER buffer{};
    buffer.AudioBytes = sizeof(pcm);
    buffer.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    auto hr = source_->SubmitSourceBuffer(&buffer);
    if (FAILED(hr)) return Failed(hr);
    slot_ = (slot_+1) % buffers_.size();
    if (!playing_ && state.BuffersQueued+1 >= 4) {
        hr = source_->Start();
        if (FAILED(hr)) return Failed(hr);
        playing_ = true;
    }
}

void AudioOutput::Report() const {
    XAUDIO2_VOICE_STATE state{};
    if (source_) source_->GetState(&state);
    std::cout << std::format("[key] AID blocks={} nonzero={} peak={} played={} underruns={} dropped={}\n",
        blocks_, nonzero_, peak_, state.SamplesPlayed, underruns_, dropped_);
}
}
