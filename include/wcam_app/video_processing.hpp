#pragma once

#include "wcam_app/camera_sources.hpp"

#include <string>

namespace wcam_app {

struct PreviewTransforms {
    bool flip_vertically = false;
    bool flip_horizontally = false;
    bool invert = false;
};

struct PreviewProcessingElements {
    GstElement* flip = nullptr;
    GstElement* inverter = nullptr;
    GstElement* inversion_selector = nullptr;
    GstElement* inversion_valve = nullptr;
    GstElement* scale_caps_filter = nullptr;
    GstElement* viewport_compositor = nullptr;
    GstElement* frame_rate_overlay = nullptr;
    GstPad* viewport_sink_pad = nullptr;
    bool flip_available = false;
    bool inversion_available = false;
    bool viewport_enabled = false;
    bool flip_horizontally = false;
    bool flip_vertically = false;
    bool invert = false;
    int input_width = 0;
    int input_height = 0;
    double scale_factor = 1.0;
};

struct WebRtcStreamElements {
    GstElement* webrtc = nullptr;
    GstElement* valve = nullptr;
    GstElement* payloader = nullptr;
};

bool append_preview_processing_chain(
    GstBin* bin,
    GstElement* input,
    GstElement* output,
    const PreviewTransforms& transforms,
    bool interactive_controls,
    PreviewProcessingElements& elements,
    std::string& error,
    WebRtcStreamElements* web_stream = nullptr,
    bool show_frame_rate_overlay = false);

bool toggle_horizontal_flip(
    PreviewProcessingElements& elements,
    std::string& status);

bool toggle_vertical_flip(
    PreviewProcessingElements& elements,
    std::string& status);

bool toggle_color_inversion(
    PreviewProcessingElements& elements,
    std::string& status);

bool adjust_output_scale(
    PreviewProcessingElements& elements,
    int direction,
    std::string& status,
    std::string& error);

}
