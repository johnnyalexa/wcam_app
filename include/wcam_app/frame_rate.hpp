#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>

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

    std::uint64_t frame_count() const noexcept
    {
        return frames_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<std::uint64_t> frames_{0};
    std::uint64_t previous_frames_ = 0;
    Clock::time_point previous_sample_{};
    double frames_per_second_ = 0.0;
    bool sampling_started_ = false;
};

struct FrameRateSummary
{
    double input_fps;
    double sink_fps;
    double difference_fps;
};

inline std::optional<double> average_frame_rate(
    std::uint64_t frames,
    double elapsed_seconds) noexcept
{
    if (frames == 0 || !std::isfinite(elapsed_seconds) || elapsed_seconds <= 0.0) {
        return std::nullopt;
    }
    const double fps = static_cast<double>(frames) / elapsed_seconds;
    return std::isfinite(fps) ? std::optional<double>{fps} : std::nullopt;
}

inline std::optional<FrameRateSummary> summarize_frame_rates(
    std::uint64_t input_frames,
    std::uint64_t sink_frames,
    double elapsed_seconds) noexcept
{
    const auto input_fps = average_frame_rate(input_frames, elapsed_seconds);
    const auto sink_fps = average_frame_rate(sink_frames, elapsed_seconds);
    if (!input_fps || !sink_fps) {
        return std::nullopt;
    }
    return FrameRateSummary{*input_fps, *sink_fps, *sink_fps - *input_fps};
}

}
