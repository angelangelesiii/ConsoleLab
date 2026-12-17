// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/audio_decoder.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

#include <miniaudio.h>

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace lab::audio {
namespace {

constexpr unsigned kMinSampleRate = 8000;
constexpr unsigned kMaxSampleRate = 768000;
constexpr unsigned kMaxChannels = 64;
constexpr size_t kDecodeChunkFrames = 4096;

inline float sanitizeFloat(float x) noexcept {
    return std::isfinite(x) ? x : 0.0f;
}

void validateSampleRate(unsigned rate, const char* label) {
    if (rate < kMinSampleRate || rate > kMaxSampleRate) {
        throw std::runtime_error(std::string(label) + " out of supported range [8000, 768000]");
    }
}

void checkBudgetStep(size_t currentUsedBytes, size_t accumulatedBytes, size_t addBytes,
                     size_t maxBudgetBytes) {
    if (currentUsedBytes > maxBudgetBytes) {
        throw std::runtime_error("Audio memory budget exceeded");
    }
    const size_t remaining = maxBudgetBytes - currentUsedBytes;
    if (addBytes > remaining || accumulatedBytes > remaining - addBytes) {
        throw std::runtime_error("Audio memory budget exceeded");
    }
}

size_t computeChunkBytes(size_t frames, unsigned channelCount) {
    const size_t frameStride = static_cast<size_t>(channelCount) * sizeof(float);
    if (frameStride == 0 || frames > std::numeric_limits<size_t>::max() / frameStride) {
        throw std::runtime_error("Audio buffer size overflow");
    }
    return frames * frameStride;
}

ma_decoder_config makeDecoderConfig(unsigned targetSampleRate) noexcept {
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, targetSampleRate);
    cfg.resampling.algorithm = ma_resample_algorithm_linear;
    cfg.resampling.linear.lpfOrder = 4;
    return cfg;
}

struct DecoderGuard {
    ma_decoder decoder{};
    bool active = false;
    ~DecoderGuard() {
        if (active) {
            ma_decoder_uninit(&decoder);
        }
    }
};

struct ConverterGuard {
    ma_data_converter converter{};
    bool active = false;
    ~ConverterGuard() {
        if (active) {
            ma_data_converter_uninit(&converter, nullptr);
        }
    }
};

std::vector<Envelope> buildEnvelopeTraces(const DecodedAudio& decoded) {
    const unsigned chCount = decoded.channelCount;
    const int64_t frames = decoded.frameCount;
    const double lengthSec =
        static_cast<double>(frames) / static_cast<double>(decoded.targetSampleRate);

    // High-detail peak + RMS envelope: ~0.5 ms bins (2000 bins/sec), capped at 600k and 1.2M/channels.
    size_t binCount = static_cast<size_t>(std::min<int64_t>(
        frames, static_cast<int64_t>(std::clamp(std::ceil(lengthSec * 2000.0), 1.0, 600000.0))));
    binCount = std::max<size_t>(1, std::min<size_t>(binCount, 1200000u / chCount));

    std::vector<Envelope> traces(chCount);
    std::vector<double> sumSq(binCount, 0.0);
    std::vector<uint32_t> hitCount(binCount, 0u);
    for (unsigned c = 0; c < chCount; ++c) {
        auto& trace = traces[c];
        trace.bins.resize(binCount);
        std::fill(sumSq.begin(), sumSq.end(), 0.0);
        std::fill(hitCount.begin(), hitCount.end(), 0u);
        const auto& channelData = decoded.pcm[c];
        for (int64_t f = 0; f < frames; ++f) {
            const size_t binIdx = static_cast<size_t>(
                (static_cast<uint64_t>(f) * static_cast<uint64_t>(binCount)) /
                static_cast<uint64_t>(frames));
            const float clamped = std::clamp(channelData[static_cast<size_t>(f)], -1.0f, 1.0f);
            trace.bins[binIdx].low = std::min(trace.bins[binIdx].low, clamped);
            trace.bins[binIdx].high = std::max(trace.bins[binIdx].high, clamped);
            sumSq[binIdx] += static_cast<double>(clamped) * static_cast<double>(clamped);
            hitCount[binIdx] += 1u;
        }
        for (size_t b = 0; b < binCount; ++b) {
            if (hitCount[b] > 0u) {
                trace.bins[b].rms =
                    static_cast<float>(std::sqrt(sumSq[b] / static_cast<double>(hitCount[b])));
            }
        }
        trace.build();
    }
    return traces;
}

DecodeResult decodeFromInitializedDecoder(ma_decoder& decoder, fs::path sourcePath, string trackName,
                                          unsigned targetSampleRate, size_t currentUsedBytes,
                                          size_t maxBudgetBytes) {
    ma_format outFormat = ma_format_unknown;
    ma_uint32 channels = 0;
    ma_uint32 outRate = 0;
    if (ma_decoder_get_data_format(&decoder, &outFormat, &channels, &outRate, nullptr, 0) !=
        MA_SUCCESS) {
        throw std::runtime_error("Failed to query decoded audio format");
    }

    ma_uint32 nativeRate = decoder.converter.sampleRateIn;
    if (decoder.pBackend != nullptr) {
        ma_format backendFmt = ma_format_unknown;
        ma_uint32 backendChans = 0;
        ma_uint32 backendRate = 0;
        if (ma_data_source_get_data_format(decoder.pBackend, &backendFmt, &backendChans, &backendRate,
                                            nullptr, 0) == MA_SUCCESS &&
            backendRate > 0) {
            nativeRate = backendRate;
        }
    }

    if (channels < 1 || channels > kMaxChannels || nativeRate == 0 || outRate != targetSampleRate) {
        throw std::runtime_error("Unsupported audio channel count or sample rate");
    }

    auto decoded = std::make_shared<DecodedAudio>();
    decoded->sourcePath = std::move(sourcePath);
    decoded->nativeSampleRate = nativeRate;
    decoded->targetSampleRate = targetSampleRate;
    decoded->channelCount = channels;
    decoded->pcm.resize(channels);

    ma_uint64 estFrames = 0;
    if (ma_decoder_get_length_in_pcm_frames(&decoder, &estFrames) == MA_SUCCESS && estFrames > 0 &&
        currentUsedBytes <= maxBudgetBytes) {
        const size_t stride = static_cast<size_t>(channels) * sizeof(float);
        const size_t maxBudgetFrames = (maxBudgetBytes - currentUsedBytes) / std::max<size_t>(1, stride);
        const size_t reserveFrames = static_cast<size_t>(
            std::min<ma_uint64>(estFrames, static_cast<ma_uint64>(maxBudgetFrames)));
        if (reserveFrames > 0) {
            for (unsigned c = 0; c < channels; ++c) {
                decoded->pcm[c].reserve(reserveFrames);
            }
        }
    }

    std::vector<float> interleaved(kDecodeChunkFrames * channels);
    size_t accumulatedBytes = 0;

    for (;;) {
        ma_uint64 framesRead = 0;
        const ma_result readRes = ma_decoder_read_pcm_frames(
            &decoder, interleaved.data(), static_cast<ma_uint64>(kDecodeChunkFrames), &framesRead);
        if (readRes != MA_SUCCESS && readRes != MA_AT_END) {
            throw std::runtime_error("Failed while decoding audio frames");
        }
        if (framesRead == 0) {
            break;
        }

        const size_t chunkFrames = static_cast<size_t>(framesRead);
        const size_t chunkBytes = computeChunkBytes(chunkFrames, channels);
        checkBudgetStep(currentUsedBytes, accumulatedBytes, chunkBytes, maxBudgetBytes);
        accumulatedBytes += chunkBytes;

        for (size_t f = 0; f < chunkFrames; ++f) {
            const size_t base = f * channels;
            for (unsigned c = 0; c < channels; ++c) {
                decoded->pcm[c].push_back(sanitizeFloat(interleaved[base + c]));
            }
        }

        if (readRes == MA_AT_END) {
            break;
        }
    }

    decoded->frameCount = static_cast<int64_t>(decoded->pcm[0].size());
    if (decoded->frameCount == 0) {
        throw std::runtime_error("Empty audio file");
    }
    for (unsigned c = 0; c < channels; ++c) {
        decoded->pcm[c].shrink_to_fit();
    }

    Clip clip;
    clip.start = 0.0;
    clip.length =
        static_cast<double>(decoded->frameCount) / static_cast<double>(decoded->targetSampleRate);
    clip.sourceOffset = 0.0;
    clip.sourceDuration = clip.length;
    clip.sourcePath = decoded->sourcePath;
    clip.traces = buildEnvelopeTraces(*decoded);
    clip.audio = decoded;

    Track track;
    track.name = std::move(trackName);
    track.channels = channels;
    track.clips.push_back(std::move(clip));

    return DecodeResult{std::move(track), std::move(decoded)};
}

} // namespace

size_t DecodedAudio::memoryBytes() const noexcept {
    size_t total = 0;
    for (const auto& ch : pcm) {
        total += ch.size() * sizeof(float);
    }
    return total;
}

size_t DecodedAudio::read(unsigned channel, int64_t frame, float* dst, size_t count) const noexcept {
    if (dst == nullptr || count == 0) {
        return 0;
    }
    if (channel >= channelCount || channel >= pcm.size() || frameCount <= 0 || pcm[channel].empty()) {
        std::fill_n(dst, count, 0.0f);
        return 0;
    }

    const int64_t availFrames =
        std::min(frameCount, static_cast<int64_t>(pcm[channel].size()));
    if (availFrames <= 0 || frame >= availFrames) {
        std::fill_n(dst, count, 0.0f);
        return 0;
    }

    size_t preZero = 0;
    int64_t srcStart = frame;
    if (frame < 0) {
        // Avoid signed overflow when frame == INT64_MIN.
        const uint64_t negOffset = static_cast<uint64_t>(-(frame + 1)) + 1ULL;
        if (negOffset >= count) {
            std::fill_n(dst, count, 0.0f);
            return 0;
        }
        preZero = static_cast<size_t>(negOffset);
        std::fill_n(dst, preZero, 0.0f);
        srcStart = 0;
    }

    const size_t remainingDst = count - preZero;
    const uint64_t srcAvail = static_cast<uint64_t>(availFrames - srcStart);
    const size_t copyCount = static_cast<size_t>(std::min<uint64_t>(remainingDst, srcAvail));
    if (copyCount > 0) {
        std::memcpy(dst + preZero, pcm[channel].data() + srcStart, copyCount * sizeof(float));
    }

    const size_t tailStart = preZero + copyCount;
    if (tailStart < count) {
        std::fill_n(dst + tailStart, count - tailStart, 0.0f);
    }
    return copyCount;
}

int64_t DecodedAudio::totalFrames() const noexcept {
    return frameCount;
}

unsigned DecodedAudio::channels() const noexcept {
    return channelCount;
}

bool isSupportedAudioExtension(const fs::path& path) {
    const auto extU8 = path.extension().u8string();
    std::string ext;
    ext.reserve(extU8.size());
    for (char8_t c : extU8) {
        ext.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return ext == ".wav" || ext == ".flac" || ext == ".mp3";
}

DecodeResult decodeAudioFile(const fs::path& file, unsigned targetSampleRate,
                             size_t currentUsedBytes, size_t maxBudgetBytes) {
    validateSampleRate(targetSampleRate, "Target sample rate");
    if (currentUsedBytes > maxBudgetBytes) {
        throw std::runtime_error("Audio memory budget exceeded");
    }
    if (file.empty()) {
        throw std::runtime_error("Empty audio file path");
    }

    const ma_decoder_config cfg = makeDecoderConfig(targetSampleRate);

    DecoderGuard guard;
#ifdef _WIN32
    const std::wstring widePath = file.wstring();
    const ma_result initRes = ma_decoder_init_file_w(widePath.c_str(), &cfg, &guard.decoder);
#else
    const auto u8 = file.u8string();
    const std::string utf8Path(u8.begin(), u8.end());
    const ma_result initRes = ma_decoder_init_file(utf8Path.c_str(), &cfg, &guard.decoder);
#endif
    if (initRes != MA_SUCCESS) {
        throw std::runtime_error("Failed to open audio file");
    }
    guard.active = true;

    const auto stemU8 = file.stem().u8string();
    string trackName(stemU8.begin(), stemU8.end());
    if (trackName.empty()) {
        trackName = "Audio";
    }

    return decodeFromInitializedDecoder(guard.decoder, file, std::move(trackName), targetSampleRate,
                                        currentUsedBytes, maxBudgetBytes);
}

DecodeResult decodeAudioMemory(const void* data, size_t bytes, string name,
                               unsigned targetSampleRate, size_t currentUsedBytes,
                               size_t maxBudgetBytes) {
    validateSampleRate(targetSampleRate, "Target sample rate");
    if (currentUsedBytes > maxBudgetBytes) {
        throw std::runtime_error("Audio memory budget exceeded");
    }
    if (data == nullptr || bytes == 0) {
        throw std::runtime_error("Empty audio buffer");
    }

    const ma_decoder_config cfg = makeDecoderConfig(targetSampleRate);

    DecoderGuard guard;
    const ma_result initRes = ma_decoder_init_memory(data, bytes, &cfg, &guard.decoder);
    if (initRes != MA_SUCCESS) {
        throw std::runtime_error("Failed to decode audio buffer");
    }
    guard.active = true;

    return decodeFromInitializedDecoder(guard.decoder, fs::path{}, std::move(name), targetSampleRate,
                                        currentUsedBytes, maxBudgetBytes);
}

std::shared_ptr<const DecodedAudio> resampleDecodedAudio(const DecodedAudio& src,
                                                         unsigned newSampleRate,
                                                         size_t maxBudgetBytes) {
    validateSampleRate(newSampleRate, "Target sample rate");
    validateSampleRate(src.targetSampleRate, "Source sample rate");
    if (src.channelCount < 1 || src.channelCount > kMaxChannels ||
        src.pcm.size() != src.channelCount || src.frameCount <= 0) {
        throw std::runtime_error("Invalid source audio for resampling");
    }
    for (unsigned c = 0; c < src.channelCount; ++c) {
        if (src.pcm[c].size() < static_cast<size_t>(src.frameCount)) {
            throw std::runtime_error("Corrupt source audio channel length");
        }
    }

    if (newSampleRate == src.targetSampleRate) {
        if (src.memoryBytes() > maxBudgetBytes) {
            throw std::runtime_error("Audio memory budget exceeded");
        }
        return std::make_shared<DecodedAudio>(src);
    }

    ma_data_converter_config cfg = ma_data_converter_config_init(
        ma_format_f32, ma_format_f32, src.channelCount, src.channelCount, src.targetSampleRate,
        newSampleRate);
    cfg.resampling = ma_resampler_config_init(ma_format_f32, src.channelCount, src.targetSampleRate,
                                              newSampleRate, ma_resample_algorithm_linear);
    cfg.resampling.linear.lpfOrder = 4;

    ConverterGuard guard;
    if (ma_data_converter_init(&cfg, nullptr, &guard.converter) != MA_SUCCESS) {
        throw std::runtime_error("Failed to initialize audio resampler");
    }
    guard.active = true;

    ma_uint64 expectedOut = 0;
    if (ma_data_converter_get_expected_output_frame_count(
            &guard.converter, static_cast<ma_uint64>(src.frameCount), &expectedOut) == MA_SUCCESS) {
        if constexpr (sizeof(ma_uint64) > sizeof(size_t)) {
            if (expectedOut > std::numeric_limits<size_t>::max()) {
                throw std::runtime_error("Audio memory budget exceeded");
            }
        }
        const size_t expectedBytes =
            computeChunkBytes(static_cast<size_t>(expectedOut), src.channelCount);
        checkBudgetStep(0, 0, expectedBytes, maxBudgetBytes);
    }

    auto dst = std::make_shared<DecodedAudio>();
    dst->sourcePath = src.sourcePath;
    dst->nativeSampleRate = src.nativeSampleRate;
    dst->targetSampleRate = newSampleRate;
    dst->channelCount = src.channelCount;
    dst->pcm.resize(src.channelCount);

    if (expectedOut > 0) {
        for (unsigned c = 0; c < src.channelCount; ++c) {
            dst->pcm[c].reserve(static_cast<size_t>(expectedOut));
        }
    }

    std::vector<float> inInterleaved(kDecodeChunkFrames * src.channelCount);
    std::vector<float> outInterleaved(kDecodeChunkFrames * src.channelCount);
    size_t accumulatedBytes = 0;

    auto appendOutput = [&](ma_uint64 framesProduced) {
        if (framesProduced == 0) {
            return;
        }
        const size_t outFrames = static_cast<size_t>(framesProduced);
        const size_t outBytes = computeChunkBytes(outFrames, src.channelCount);
        checkBudgetStep(0, accumulatedBytes, outBytes, maxBudgetBytes);
        accumulatedBytes += outBytes;

        for (size_t f = 0; f < outFrames; ++f) {
            const size_t base = f * src.channelCount;
            for (unsigned c = 0; c < src.channelCount; ++c) {
                dst->pcm[c].push_back(sanitizeFloat(outInterleaved[base + c]));
            }
        }
    };

    const size_t totalIn = static_cast<size_t>(src.frameCount);
    for (size_t pos = 0; pos < totalIn;) {
        const size_t chunkFrames = std::min(kDecodeChunkFrames, totalIn - pos);
        for (size_t f = 0; f < chunkFrames; ++f) {
            const size_t base = f * src.channelCount;
            for (unsigned c = 0; c < src.channelCount; ++c) {
                inInterleaved[base + c] = src.pcm[c][pos + f];
            }
        }

        size_t inOffset = 0;
        while (inOffset < chunkFrames) {
            ma_uint64 inCount = static_cast<ma_uint64>(chunkFrames - inOffset);
            ma_uint64 outCount = static_cast<ma_uint64>(kDecodeChunkFrames);
            const ma_result convRes = ma_data_converter_process_pcm_frames(
                &guard.converter, inInterleaved.data() + inOffset * src.channelCount, &inCount,
                outInterleaved.data(), &outCount);
            if (convRes != MA_SUCCESS) {
                throw std::runtime_error("Failed during audio resampling");
            }
            appendOutput(outCount);
            inOffset += static_cast<size_t>(inCount);
            if (inCount == 0 && outCount == 0) {
                break;
            }
        }
        pos += chunkFrames;
    }

    // Drain any buffered output frame ready from already-consumed input without feeding extra zeros.
    for (;;) {
        ma_uint64 zeroIn = 0;
        ma_uint64 outCount = static_cast<ma_uint64>(kDecodeChunkFrames);
        const ma_result drainRes = ma_data_converter_process_pcm_frames(
            &guard.converter, nullptr, &zeroIn, outInterleaved.data(), &outCount);
        if (drainRes != MA_SUCCESS || outCount == 0) {
            break;
        }
        appendOutput(outCount);
    }

    dst->frameCount = static_cast<int64_t>(dst->pcm[0].size());
    if (dst->frameCount == 0) {
        throw std::runtime_error("Resampled audio produced zero frames");
    }
    return dst;
}

} // namespace lab::audio
