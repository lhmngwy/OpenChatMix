#include "noise_processor.h"

#include <algorithm>
#include <mutex>

extern "C" {
#include "../third_party/rnnoise/include/rnnoise.h"
}

namespace {

constexpr float kRnnoiseScale = 32768.0f;
constexpr float kGateOpen = 0.6f;
constexpr int kGateHoldBlocks = 30;  // 300 ms, so word endings and short pauses pass.
constexpr float kGateClosed = 0.03f;

size_t SupportedChannels(uint32_t rate, int channels) {
    // shortcut: bridge formats without an integral 10 ms frame count bypass; add fractional framing if needed.
    return rate >= 8000 && rate <= 192000 && rate % 100 == 0 && channels >= 1 && channels <= 8 ? channels : 0;
}

void Resample(const float* in, size_t inCount, size_t inStride, float* out, size_t outCount, size_t outStride,
              float& previous) {
    if (inCount == outCount) {
        for (size_t i = 0; i < outCount; ++i) {
            out[i * outStride] = in[i * inStride];
        }
        return;
    }
    // End each block on its last input sample; carry the preceding sample across block boundaries.
    for (size_t i = 0; i < outCount; ++i) {
        const size_t phase = (i + 1) * inCount;
        const size_t right = (phase - 1) / outCount;
        const float fraction = static_cast<float>((phase - 1) % outCount + 1) / static_cast<float>(outCount);
        const float left = right == 0 ? previous : in[(right - 1) * inStride];
        out[i * outStride] = left + (in[right * inStride] - left) * fraction;
    }
    previous = in[(inCount - 1) * inStride];
}

}  // namespace

NoiseProcessor::NoiseProcessor() {
    // RNNoise's shared FFT tables are published during initialization, not processing.
    static std::mutex initMutex;
    const std::scoped_lock lock(initMutex);
    denoise_ = rnnoise_create(nullptr);
}

NoiseProcessor::~NoiseProcessor() {
    if (denoise_) {
        rnnoise_destroy(denoise_);
    }
}

void NoiseProcessor::Reset() {
    if (denoise_) {
        rnnoise_reset(denoise_);
    }
    gateGain_ = 1.0f;
    gateHold_ = 0;
}

void NoiseProcessor::Process(float* block, NoiseSuppression mode) {
    if (mode == NoiseSuppression::Off) {
        gateGain_ = 1.0f;
        gateHold_ = 0;
        return;
    }
    if (!denoise_) {
        return;
    }
    float frame[kBlock];
    for (size_t i = 0; i < kBlock; ++i) {
        frame[i] = block[i] * kRnnoiseScale;
    }
    const float voice = rnnoise_process_frame(denoise_, frame, frame);
    float target = 1.0f;
    if (mode == NoiseSuppression::Strong) {
        if (voice >= kGateOpen) {
            gateHold_ = kGateHoldBlocks;
        } else if (gateHold_ > 0) {
            --gateHold_;
        }
        target = gateHold_ > 0 ? 1.0f : kGateClosed;
    }
    // Opens within one block, closes over about five, without steps inside a block.
    const float start = gateGain_;
    gateGain_ = target > gateGain_ ? target : gateGain_ + (target - gateGain_) * 0.2f;
    for (size_t i = 0; i < kBlock; ++i) {
        const float gain = start + (gateGain_ - start) * static_cast<float>(i + 1) / kBlock;
        block[i] = frame[i] / kRnnoiseScale * gain;
    }
}

ChatNoiseProcessor::ChatNoiseProcessor(uint32_t rate, int channels)
    : blockFrames_(rate / 100), filters_(SupportedChannels(rate, channels)), block_(blockFrames_ * filters_.size()) {
    if (std::any_of(filters_.begin(), filters_.end(), [](const Channel& c) { return !c.filter.Available(); })) {
        filters_.clear();
    }
}

void ChatNoiseProcessor::Reset() {
    if (!active_) {
        return;
    }
    active_ = false;
    cursor_ = 0;
    std::fill(block_.begin(), block_.end(), 0.0f);
    for (Channel& channel : filters_) {
        channel.filter.Reset();
        channel.previousIn = channel.previousOut = 0.0f;
    }
}

void ChatNoiseProcessor::Process(float* samples, size_t frames, NoiseSuppression mode) {
    if (mode == NoiseSuppression::Off || !Available()) {
        Reset();
        return;
    }
    const size_t channels = filters_.size();
    active_ = true;
    while (frames > 0) {
        if (cursor_ == 0) {
            blockMode_ = mode;
        }
        const size_t count = std::min(frames, blockFrames_ - cursor_);
        std::swap_ranges(samples, samples + count * channels, block_.data() + cursor_ * channels);
        samples += count * channels;
        frames -= count;
        cursor_ += count;
        if (cursor_ == blockFrames_) {
            for (size_t c = 0; c < channels; ++c) {
                Channel& channel = filters_[c];
                float frame[NoiseProcessor::kBlock];
                Resample(block_.data() + c, blockFrames_, channels, frame, NoiseProcessor::kBlock, 1, channel.previousIn);
                channel.filter.Process(frame, blockMode_);
                Resample(frame, NoiseProcessor::kBlock, 1, block_.data() + c, blockFrames_, channels, channel.previousOut);
            }
            cursor_ = 0;
        }
    }
}
