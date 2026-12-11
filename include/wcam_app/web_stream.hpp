#pragma once

#include "wcam_app/video_processing.hpp"

#include <memory>
#include <string>

namespace wcam_app {

class WebStreamServer
{
public:
    WebStreamServer(
        GstBin* pipeline,
        GstElement* webrtc,
        GstElement* valve,
        GstElement* payloader,
        PreviewProcessingElements& processing);
    ~WebStreamServer();

    WebStreamServer(const WebStreamServer&) = delete;
    WebStreamServer& operator=(const WebStreamServer&) = delete;

    bool start(std::string& error);
    void dispatch();
    void publish_controls(const std::string& status);
    void publish_input_fps(double frames_per_second);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
