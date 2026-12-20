#include "../src/drift_queue.h"
#include "../src/noise_processor.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <vector>

// Only the test copies of the two RNNoise objects use this allocator.
static std::atomic<int> allocationCalls = 0;
static int failAt = 0;
extern "C" void* ChatTestMalloc(size_t size) {
    return ++allocationCalls == failAt ? nullptr : std::malloc(size);
}
extern "C" void* ChatTestCalloc(size_t count, size_t size) {
    return ++allocationCalls == failAt ? nullptr : std::calloc(count, size);
}

namespace {

std::vector<float> StereoInput(size_t frames) {
    std::vector<float> samples(frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        samples[2 * i] = 0.1f * std::sin(static_cast<float>(i) * 0.03f);
    }
    return samples;
}

void CheckConcurrentStartup() {
    std::barrier start(2);
    auto micOutput = StereoInput(4800);
    auto chatOutput = micOutput;
    const auto micWork = [&](std::vector<float>& samples) {
        NoiseProcessor mic;
        assert(mic.Available());
        for (size_t i = 0; i < samples.size(); i += NoiseProcessor::kBlock) {
            mic.Process(samples.data() + i, NoiseSuppression::Standard);
        }
    };
    const auto chatWork = [&](std::vector<float>& samples) {
        ChatNoiseProcessor chat(48000, 2);
        assert(chat.Available());
        chat.Process(samples.data(), samples.size() / 2, NoiseSuppression::Strong);
    };
    std::jthread mic([&] { start.arrive_and_wait(); micWork(micOutput); });
    start.arrive_and_wait();
    chatWork(chatOutput);
    mic.join();
    // Three shared FFT allocations, plus four allocations for each of three stream states.
    assert(allocationCalls == 15);
    auto micExpected = StereoInput(4800);
    auto chatExpected = micExpected;
    micWork(micExpected);
    chatWork(chatExpected);
    assert(allocationCalls == 27 && micOutput == micExpected && chatOutput == chatExpected);
}

void CheckAllocationFailure(int allocation) {
    failAt = allocation;
    ChatNoiseProcessor failed(48000, 2);
    const auto input = StereoInput(4800);
    auto actual = input;
    failed.Process(actual.data(), actual.size() / 2, NoiseSuppression::Standard);
    assert(!failed.Available() && actual == input);
    failAt = 0;
    ChatNoiseProcessor recovered(48000, 2);
    assert(recovered.Available());
    recovered.Process(actual.data(), actual.size() / 2, NoiseSuppression::Standard);
    failAt = allocationCalls + 1;
    recovered.Reset();
    assert(allocationCalls < failAt && recovered.Available());
}

void CheckDiscontinuity(size_t chunk) {
    constexpr size_t kFrames = 4800;
    DriftQueue queue(2, 2 * kFrames, 48000);
    const auto next = StereoInput(kFrames);
    const std::vector<float> prior(2 * kFrames, 0.5f);
    ChatNoiseProcessor filter(48000, 2);
    queue.Push(prior.data(), kFrames, 2);
    std::vector<float> submitted(2 * 1001);
    queue.Steer(queue.Size() + 120, kFrames / 2, 0.01);
    assert(queue.Pop(submitted.data(), 1001, 1.0f, 1.0f) == 1001);
    filter.Process(submitted.data(), 1001, NoiseSuppression::Standard);
    // Two flagged capture packets arrive while submitted playback is still pending.
    for (int i = 0; i < 2; ++i) {
        assert(queue.Size() > 0);
        queue.Discontinuity();
        filter.Reset();
        queue.Push(i == 0 ? prior.data() : next.data(), kFrames, 2);
    }
    DriftQueue freshQueue(2, 2 * kFrames, 48000);
    freshQueue.Steer(kFrames + 120, kFrames / 2, 0.01);
    freshQueue.Discontinuity();
    freshQueue.Push(next.data(), kFrames, 2);
    std::vector<float> actual(2 * kFrames), expected(2 * kFrames);
    size_t count = freshQueue.Pop(expected.data(), kFrames, 1.0f, 1.0f);
    ChatNoiseProcessor fresh(48000, 2);
    fresh.Process(expected.data(), count, NoiseSuppression::Standard);
    for (size_t offset = 0; offset < count;) {
        const size_t n = queue.Pop(actual.data() + 2 * offset, std::min(chunk, count - offset), 1.0f, 1.0f);
        assert(n > 0);
        filter.Process(actual.data() + 2 * offset, n, NoiseSuppression::Standard);
        offset += n;
    }
    assert(actual == expected);
}

void CheckStereo(uint32_t rate) {
    ChatNoiseProcessor whole(rate, 2);
    ChatNoiseProcessor chunked(rate, 2);
    const size_t block = rate / 100;
    assert(whole.Available() && whole.DelayFrames() == 2 * block);
    const auto input = StereoInput(40 * block);
    auto expected = input;
    whole.Process(expected.data(), expected.size() / 2, NoiseSuppression::Standard);
    auto actual = input;
    for (size_t offset = 0; offset < actual.size() / 2;) {
        const size_t n = std::min<size_t>(137, actual.size() / 2 - offset);
        chunked.Process(actual.data() + 2 * offset, n, NoiseSuppression::Standard);
        offset += n;
    }
    assert(actual == expected);
    assert(std::all_of(actual.begin(), actual.begin() + 2 * block, [](float s) { return s == 0.0f; }));
    float peak = 0.0f;
    for (size_t i = 0; i < actual.size(); i += 2) {
        assert(std::isfinite(actual[i]) && std::abs(actual[i + 1]) < 1e-6f);
        peak = std::max(peak, std::abs(actual[i]));
    }
    assert(peak > 1e-6f);

    // With each processor partway through a block, changing mode takes effect on the next block.
    auto mid = StereoInput(2 * block);
    auto boundary = mid;
    whole.Process(mid.data(), block / 2, NoiseSuppression::Standard);
    whole.Process(mid.data() + 2 * (block / 2), 2 * block - block / 2, NoiseSuppression::Strong);
    chunked.Process(boundary.data(), block, NoiseSuppression::Standard);
    chunked.Process(boundary.data() + 2 * block, block, NoiseSuppression::Strong);
    assert(mid == boundary);

    std::vector<float> tail(2 * whole.DelayFrames(), 0.0f);
    whole.Process(tail.data(), tail.size() / 2, NoiseSuppression::Strong);
    assert(std::any_of(tail.begin(), tail.end(), [](float s) { return std::abs(s) > 1e-6f; }));
    whole.Reset();
    whole.Reset();
    chunked.Process(nullptr, 0, NoiseSuppression::Off);
    auto dry = input;
    chunked.Process(dry.data(), dry.size() / 2, NoiseSuppression::Off);
    assert(dry == input);
    auto afterReset = input;
    auto afterOff = input;
    whole.Process(afterReset.data(), afterReset.size() / 2, NoiseSuppression::Standard);
    chunked.Process(afterOff.data(), afterOff.size() / 2, NoiseSuppression::Standard);
    assert(afterReset == expected && afterOff == expected);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2) {
        CheckAllocationFailure(std::atoi(argv[1]));
        return 0;
    }
    CheckConcurrentStartup();
    CheckDiscontinuity(137);
    CheckDiscontinuity(4800);
    CheckStereo(48000);
    CheckStereo(44100);
    ChatNoiseProcessor unsupported(22050, 2);
    auto dry = StereoInput(10);
    const auto original = dry;
    unsupported.Process(dry.data(), dry.size() / 2, NoiseSuppression::Strong);
    assert(!unsupported.Available() && dry == original);
}
