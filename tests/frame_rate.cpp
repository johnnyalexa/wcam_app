#include "wcam_app/frame_rate.hpp"

#include <cmath>
#include <iostream>
#include <limits>

int main()
{
    using namespace std::chrono_literals;
    using Clock = wcam_app::FrameRateCounter::Clock;

    wcam_app::FrameRateCounter counter;
    const Clock::time_point start{};
    counter.start_sampling(start);

    if (counter.sample(start + 100ms)) {
        std::cerr << "Frame rate sample started before any frames arrived.\n";
        return 1;
    }

    counter.record_frame();
    if (counter.sample(start + 200ms)) {
        std::cerr << "Frame rate sample became available before one second "
            "of frames.\n";
        return 1;
    }

    for (int frame = 0; frame < 30; ++frame) {
        counter.record_frame();
    }

    if (!counter.sample(start + 1200ms)
        || std::abs(counter.frames_per_second() - 30.0) > 0.001) {
        std::cerr << "Frame rate counter did not report 30 FPS.\n";
        return 1;
    }

    for (int frame = 0; frame < 15; ++frame) {
        counter.record_frame();
    }
    if (!counter.sample(start + 2200ms)
        || std::abs(counter.frames_per_second() - 15.0) > 0.001) {
        std::cerr << "Frame rate counter did not report 15 FPS.\n";
        return 1;
    }

    const auto summary = wcam_app::summarize_frame_rates(90, 75, 3.0);
    if (!summary || std::abs(summary->input_fps - 30.0) > 0.001
        || std::abs(summary->sink_fps - 25.0) > 0.001
        || std::abs(summary->difference_fps - (-5.0)) > 0.001) {
        std::cerr << "Frame rate summary did not compare the full interval.\n";
        return 1;
    }

    const auto input_only = wcam_app::average_frame_rate(90, 3.0);
    if (!input_only || std::abs(*input_only - 30.0) > 0.001
        || wcam_app::average_frame_rate(0, 3.0)) {
        std::cerr << "Input-only frame rate was not reported correctly.\n";
        return 1;
    }

    const auto repeated = wcam_app::summarize_frame_rates(30, 45, 1.5);
    if (!repeated || std::abs(repeated->difference_fps - 10.0) > 0.001) {
        std::cerr << "Frame rate summary lost a positive sink-input difference.\n";
        return 1;
    }
    if (wcam_app::summarize_frame_rates(0, 10, 1.0)
        || wcam_app::summarize_frame_rates(10, 0, 1.0)
        || wcam_app::summarize_frame_rates(10, 10, 0.0)
        || wcam_app::summarize_frame_rates(
            10, 10, std::numeric_limits<double>::quiet_NaN())
        || wcam_app::summarize_frame_rates(
            10, 10, std::numeric_limits<double>::denorm_min())) {
        std::cerr << "Frame rate summary accepted an invalid measurement.\n";
        return 1;
    }

    return 0;
}
