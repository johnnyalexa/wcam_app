#pragma once

#include <gst/gst.h>

#include <cstddef>
#include <memory>
#include <optional>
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

struct GstCapsDeleter {
    void operator()(GstCaps* caps) const noexcept
    {
        if (caps != nullptr) {
            gst_caps_unref(caps);
        }
    }
};

using CameraSourceCaps = std::unique_ptr<GstCaps, GstCapsDeleter>;

struct CameraResolution {
    int width;
    int height;
};

struct CameraSourceInfo {
    std::string display_name;
    std::string device_path;
    std::vector<CameraResolution> supported_resolutions;
};

bool discover_camera_sources(
    std::vector<CameraSourceInfo>& sources,
    std::string& error);

CameraSourceElement create_camera_source_element(
    std::size_t index,
    const std::optional<CameraResolution>& requested_resolution,
    const std::vector<CameraResolution>& preferred_resolutions,
    CameraSourceInfo& source_info,
    std::optional<CameraResolution>& effective_resolution,
    CameraSourceCaps& resolution_caps,
    std::string& error);

}
