#pragma once

#include "wcam_app/camera_sources.hpp"

#include <string>

namespace wcam_app {

struct PreviewTransforms {
    bool flip_vertically = false;
    bool flip_horizontally = false;
    bool invert = false;
};

bool run_video_preview(
    CameraSourceElement source,
    CameraSourceCaps resolution_caps,
    const PreviewTransforms& transforms,
    std::string& error);

}
