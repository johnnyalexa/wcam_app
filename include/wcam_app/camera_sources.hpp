#pragma once

#include <string>
#include <vector>

namespace wcam_app {

struct CameraSourceInfo {
    std::string display_name;
    std::string device_path;
};

bool discover_camera_sources(
    std::vector<CameraSourceInfo>& sources,
    std::string& error);

}
