#include "wcam_app/frame_rate.hpp"

#include <cmath>
#include <iostream>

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

    return 0;
}
