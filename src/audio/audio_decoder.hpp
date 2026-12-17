// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "core/session.hpp"
#include "dsp/console_engine.hpp"

namespace lab::audio {

// De-interleaved decoded PCM audio storage with real-time-safe TrackReader access.
struct DecodedAudio : lab::dsp::TrackReader {
    fs::path sourcePath;
    unsigned nativeSampleRate = 0;
    unsigned targetSampleRate = 0;
    unsigned channelCount = 0;
    int64_t frameCount = 0;
    std::vector<std::vector<float>> pcm;

    size_t memoryBytes() const noexcept;
    size_t read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept override;
    int64_t totalFrames() const noexcept override;
    unsigned channels() const noexcept override;
};

struct DecodeResult {
    Track track;
    std::shared_ptr<const DecodedAudio> audio;
};

inline constexpr size_t defaultAudioMemoryBudget = 2ull * 1024 * 1024 * 1024;

bool isSupportedAudioExtension(const fs::path& path);

DecodeResult decodeAudioFile(const fs::path& file, unsigned targetSampleRate,
                             size_t currentUsedBytes = 0,
                             size_t maxBudgetBytes = defaultAudioMemoryBudget);

DecodeResult decodeAudioMemory(const void* data, size_t bytes, string name,
                               unsigned targetSampleRate, size_t currentUsedBytes = 0,
                               size_t maxBudgetBytes = defaultAudioMemoryBudget);

std::shared_ptr<const DecodedAudio> resampleDecodedAudio(
    const DecodedAudio& src, unsigned newSampleRate,
    size_t maxBudgetBytes = defaultAudioMemoryBudget);

} // namespace lab::audio
