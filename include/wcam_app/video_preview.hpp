#pragma once

#include "wcam_app/video_processing.hpp"

#include <string>

namespace wcam_app {

bool run_video_preview(
    CameraSourceElement source,
    CameraSourceCaps resolution_caps,
    const PreviewTransforms& transforms,
    bool web_stream_enabled,
    std::string& error);

}
