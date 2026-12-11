#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace wcam_app {

class FrameRateCounter
{
public:
    using Clock = std::chrono::steady_clock;

    void record_frame() noexcept
    {
        frames_.fetch_add(1, std::memory_order_relaxed);
    }

    void start_sampling(Clock::time_point now = Clock::now()) noexcept
    {
        previous_frames_ = frames_.load(std::memory_order_relaxed);
        previous_sample_ = now;
        frames_per_second_ = 0.0;
        sampling_started_ = false;
    }

    bool sample(Clock::time_point now = Clock::now()) noexcept
    {
        const std::uint64_t current_frames =
            frames_.load(std::memory_order_relaxed);
        if (!sampling_started_) {
            if (current_frames == previous_frames_) {
                return false;
            }
            previous_frames_ = current_frames;
            previous_sample_ = now;
            sampling_started_ = true;
            return false;
        }

        const double elapsed =
            std::chrono::duration<double>(now - previous_sample_).count();
        if (elapsed < 1.0) {
            return false;
        }

        frames_per_second_ =
            static_cast<double>(current_frames - previous_frames_) / elapsed;
        previous_frames_ = current_frames;
        previous_sample_ = now;
        return true;
    }

    double frames_per_second() const noexcept
    {
        return frames_per_second_;
    }

private:
    std::atomic<std::uint64_t> frames_{0};
    std::uint64_t previous_frames_ = 0;
    Clock::time_point previous_sample_{};
    double frames_per_second_ = 0.0;
    bool sampling_started_ = false;
};

}
