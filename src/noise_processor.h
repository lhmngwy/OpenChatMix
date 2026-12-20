#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct DenoiseState;

// Order matches the panel and the INI names.
enum class NoiseSuppression { Off, Standard, Strong };
inline constexpr int kNoiseSuppressionCount = 3;

class NoiseProcessor {
public:
    static constexpr uint32_t kRate = 48000;
    static constexpr size_t kBlock = 480;

    NoiseProcessor();
    ~NoiseProcessor();
    NoiseProcessor(const NoiseProcessor&) = delete;
    NoiseProcessor& operator=(const NoiseProcessor&) = delete;

    bool Available() const { return denoise_ != nullptr; }
    void Reset();
    void Process(float* block, NoiseSuppression mode);

private:
    DenoiseState* denoise_ = nullptr;
    float gateGain_ = 1.0f;
    int gateHold_ = 0;
};

// Adapts arbitrary interleaved bridge buffers to the mono RNNoise frames, without folding stereo to mono.
// One assembly block and one RNNoise overlap block of delay. Owned by the audio thread.
class ChatNoiseProcessor {
public:
    ChatNoiseProcessor(uint32_t rate, int channels);
    bool Available() const { return !filters_.empty(); }
    size_t DelayFrames() const { return 2 * blockFrames_; }
    void Reset();
    void Process(float* samples, size_t frames, NoiseSuppression mode);

private:
    struct Channel {
        NoiseProcessor filter;
        float previousIn = 0.0f;
        float previousOut = 0.0f;
    };

    size_t blockFrames_;
    size_t cursor_ = 0;
    bool active_ = false;
    NoiseSuppression blockMode_ = NoiseSuppression::Off;
    std::vector<Channel> filters_;
    std::vector<float> block_;
};
