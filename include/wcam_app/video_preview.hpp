#pragma once

#include "wcam_app/camera_sources.hpp"

#include <string>

namespace wcam_app {

bool run_video_preview(
    CameraSourceElement source,
    CameraSourceCaps resolution_caps,
    std::string& error);

}
