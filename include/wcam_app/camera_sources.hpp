#pragma once

#include <gst/gst.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace wcam_app {

struct GstElementDeleter {
    void operator()(GstElement* element) const noexcept
    {
        if (element != nullptr) {
            gst_object_unref(element);
        }
    }
};

using CameraSourceElement = std::unique_ptr<GstElement, GstElementDeleter>;

struct CameraSourceInfo {
    std::string display_name;
    std::string device_path;
};

bool discover_camera_sources(
    std::vector<CameraSourceInfo>& sources,
    std::string& error);

CameraSourceElement create_camera_source_element(
    std::size_t index,
    CameraSourceInfo& source_info,
    std::string& error);

}
