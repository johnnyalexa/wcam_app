#include "wcam_app/video_processing.hpp"

#include <gst/app/gstappsink.h>
#include <gst/gst.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

namespace {

struct PipelineDeleter {
    void operator()(GstElement* pipeline) const noexcept
    {
        if (pipeline != nullptr) {
            gst_element_set_state(pipeline, GST_STATE_NULL);
            gst_object_unref(pipeline);
        }
    }
};

struct SampleDeleter {
    void operator()(GstSample* sample) const noexcept
    {
        if (sample != nullptr) {
            gst_sample_unref(sample);
        }
    }
};

using PipelineHandle = std::unique_ptr<GstElement, PipelineDeleter>;
using SampleHandle = std::unique_ptr<GstSample, SampleDeleter>;
using Rgb = std::array<guint8, 3>;

GstPadProbeReturn capture_stream_thread(
    GstPad*,
    GstPadProbeInfo*,
    gpointer thread_data)
{
    auto* thread = static_cast<std::atomic<GThread*>*>(thread_data);
    thread->store(g_thread_self(), std::memory_order_relaxed);
    return GST_PAD_PROBE_OK;
}

bool read_pixel(
    GstSample* sample,
    int x,
    int y,
    Rgb& color,
    std::string& error)
{
    GstCaps* caps = gst_sample_get_caps(sample);
    const GstStructure* structure = caps != nullptr
        ? gst_caps_get_structure(caps, 0)
        : nullptr;
    const gchar* format = structure != nullptr
        ? gst_structure_get_string(structure, "format")
        : nullptr;
    gint width = 0;
    gint height = 0;
    if (structure == nullptr || format == nullptr
        || std::string(format) != "RGBA"
        || !gst_structure_get_int(structure, "width", &width)
        || !gst_structure_get_int(structure, "height", &height)
        || width != 320 || height != 240) {
        error = "The preview frame did not have 320x240 RGBA caps.";
        return false;
    }

    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map = GST_MAP_INFO_INIT;
    if (buffer == nullptr || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        error = "The preview frame could not be mapped for pixel checks.";
        return false;
    }
    if (map.size < 320 * 240 * 4) {
        gst_buffer_unmap(buffer, &map);
        error = "The preview frame is too small for 320x240 RGBA pixels.";
        return false;
    }

    const guint8* pixel = map.data + y * 320 * 4 + x * 4;
    color = {pixel[0], pixel[1], pixel[2]};
    gst_buffer_unmap(buffer, &map);
    return true;
}

int color_distance(const Rgb& left, const Rgb& right)
{
    return std::abs(static_cast<int>(left[0]) - right[0])
        + std::abs(static_cast<int>(left[1]) - right[1])
        + std::abs(static_cast<int>(left[2]) - right[2]);
}

bool check_centered_zoom_in(
    GstAppSink* sink,
    const Rgb& original_left,
    const Rgb& original_left_crop,
    const Rgb& original_right,
    const Rgb& original_right_crop,
    const Rgb& original_top,
    const Rgb& original_top_crop,
    const Rgb& original_bottom,
    const Rgb& original_bottom_crop,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }

        Rgb left_edge{};
        Rgb right_edge{};
        Rgb top_edge{};
        Rgb bottom_edge{};
        if (!read_pixel(sample.get(), 0, 120, left_edge, error)
            || !read_pixel(sample.get(), 319, 120, right_edge, error)
            || !read_pixel(sample.get(), 160, 0, top_edge, error)
            || !read_pixel(sample.get(), 160, 239, bottom_edge, error)) {
            return false;
        }
        if (color_distance(left_edge, original_left_crop)
                < color_distance(left_edge, original_left)
            && color_distance(right_edge, original_right_crop)
                < color_distance(right_edge, original_right)
            && color_distance(top_edge, original_top_crop)
                < color_distance(top_edge, original_top)
            && color_distance(bottom_edge, original_bottom_crop)
                < color_distance(bottom_edge, original_bottom)) {
            return true;
        }
    }

    error = "The zoomed frame edges do not show a centered crop.";
    return false;
}

bool check_center_pixel(
    GstAppSink* sink,
    bool should_be_white,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }

        Rgb center{};
        if (!read_pixel(sample.get(), 160, 120, center, error)) {
            return false;
        }
        const bool is_white =
            center[0] >= 240 && center[1] >= 240 && center[2] >= 240;
        const bool is_black =
            center[0] <= 16 && center[1] <= 16 && center[2] <= 16;
        if ((should_be_white && is_white) || (!should_be_white && is_black)) {
            return true;
        }
    }

    error = should_be_white
        ? "The center pixel did not return to white after inversion was disabled."
        : "The center pixel did not turn black after inversion was enabled.";
    return false;
}

bool read_pixel_pair(
    GstAppSink* sink,
    int first_x,
    int first_y,
    int second_x,
    int second_y,
    Rgb& first,
    Rgb& second,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }
        if (!read_pixel(sample.get(), first_x, first_y, first, error)
            || !read_pixel(sample.get(), second_x, second_y, second, error)) {
            return false;
        }
        if (color_distance(first, second) >= 100) {
            return true;
        }
    }

    error = "Could not capture an asymmetric frame for the flip check.";
    return false;
}

bool check_pixel_matches(
    GstAppSink* sink,
    int x,
    int y,
    const Rgb& expected,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    Rgb last_actual{};
    bool received_sample = false;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }

        received_sample = true;
        if (!read_pixel(sample.get(), x, y, last_actual, error)) {
            return false;
        }
        if (color_distance(last_actual, expected) <= 30) {
            return true;
        }
    }

    if (!received_sample) {
        error = "No frame reached the appsink while waiting for the flipped pixel.";
        return false;
    }

    error = "Flipped pixel mismatch at (" + std::to_string(x) + ","
        + std::to_string(y) + "): expected "
        + std::to_string(expected[0]) + "," + std::to_string(expected[1]) + ","
        + std::to_string(expected[2]) + "; got "
        + std::to_string(last_actual[0]) + ","
        + std::to_string(last_actual[1]) + ","
        + std::to_string(last_actual[2]) + ".";
    return false;
}

bool check_sample_dimensions(
    GstAppSink* sink,
    int expected_width,
    int expected_height,
    std::string& error);

bool run_live_flip_inversion_checks(std::string& error)
{
    PipelineHandle pipeline(gst_pipeline_new("video-flip-inversion-test"));
    GstElement* source = gst_element_factory_make("videotestsrc", "flip-source");
    GstElement* input_caps_filter =
        gst_element_factory_make("capsfilter", "flip-input-caps");
    GstElement* input_converter =
        gst_element_factory_make("videoconvert", "flip-input-converter");
    GstElement* sink_element = gst_element_factory_make("appsink", "flip-sink");
    if (!pipeline || source == nullptr || input_caps_filter == nullptr
        || input_converter == nullptr || sink_element == nullptr) {
        error = "Could not create the flip/inversion test pipeline.";
        if (source != nullptr) {
            gst_object_unref(source);
        }
        if (input_caps_filter != nullptr) {
            gst_object_unref(input_caps_filter);
        }
        if (input_converter != nullptr) {
            gst_object_unref(input_converter);
        }
        if (sink_element != nullptr) {
            gst_object_unref(sink_element);
        }
        return false;
    }

    GstCaps* input_caps = gst_caps_new_simple(
        "video/x-raw",
        "width",
        G_TYPE_INT,
        320,
        "height",
        G_TYPE_INT,
        240,
        "framerate",
        GST_TYPE_FRACTION,
        30,
        1,
        nullptr);
    GstCaps* sink_caps = gst_caps_new_simple(
        "video/x-raw",
        "format",
        G_TYPE_STRING,
        "RGBA",
        "width",
        G_TYPE_INT,
        320,
        "height",
        G_TYPE_INT,
        240,
        nullptr);
    if (input_caps == nullptr || sink_caps == nullptr) {
        if (input_caps != nullptr) {
            gst_caps_unref(input_caps);
        }
        if (sink_caps != nullptr) {
            gst_caps_unref(sink_caps);
        }
        error = "Could not create caps for the flip/inversion test pipeline.";
        gst_object_unref(source);
        gst_object_unref(input_caps_filter);
        gst_object_unref(input_converter);
        gst_object_unref(sink_element);
        return false;
    }

    g_object_set(input_caps_filter, "caps", input_caps, nullptr);
    g_object_set(sink_element, "caps", sink_caps, nullptr);
    gst_caps_unref(input_caps);
    gst_caps_unref(sink_caps);
    g_object_set(source, "pattern", 0, "is-live", TRUE, nullptr);
    g_object_set(
        sink_element,
        "sync",
        FALSE,
        "max-buffers",
        4,
        "drop",
        TRUE,
        nullptr);
    gst_bin_add_many(
        GST_BIN(pipeline.get()),
        source,
        input_caps_filter,
        input_converter,
        sink_element,
        nullptr);
    if (!gst_element_link_many(
            source,
            input_caps_filter,
            input_converter,
            nullptr)) {
        error = "Could not link the flip/inversion test source.";
        return false;
    }

    wcam_app::PreviewProcessingElements processing;
    if (!wcam_app::append_preview_processing_chain(
            GST_BIN(pipeline.get()),
            input_converter,
            sink_element,
            {},
            true,
            processing,
            error)) {
        return false;
    }
    if (!processing.flip_available) {
        return true;
    }
    if (gst_element_set_state(pipeline.get(), GST_STATE_PLAYING)
        == GST_STATE_CHANGE_FAILURE) {
        error = "Could not start the flip/inversion test pipeline.";
        return false;
    }

    GstAppSink* sink = GST_APP_SINK(sink_element);
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        return false;
    }

    std::string status;
    Rgb left{};
    Rgb right{};
    if (!read_pixel_pair(sink, 20, 120, 299, 120, left, right, error)) {
        return false;
    }
    if (!wcam_app::toggle_horizontal_flip(processing, status)
        || !check_pixel_matches(sink, 20, 120, right, error)
        || !wcam_app::toggle_horizontal_flip(processing, status)
        || !check_pixel_matches(sink, 20, 120, left, error)) {
        if (error.empty()) {
            error = status;
        }
        return false;
    }

    Rgb top{};
    Rgb bottom{};
    if (!read_pixel_pair(sink, 160, 20, 160, 219, top, bottom, error)) {
        return false;
    }
    if (!wcam_app::toggle_vertical_flip(processing, status)
        || !check_pixel_matches(sink, 160, 20, bottom, error)
        || !wcam_app::toggle_vertical_flip(processing, status)
        || !check_pixel_matches(sink, 160, 20, top, error)) {
        if (error.empty()) {
            error = status;
        }
        return false;
    }

    if (!processing.inversion_available) {
        return true;
    }
    const Rgb inverted_left{
        static_cast<guint8>(255U - left[0]),
        static_cast<guint8>(255U - left[1]),
        static_cast<guint8>(255U - left[2])};
    const Rgb inverted_right{
        static_cast<guint8>(255U - right[0]),
        static_cast<guint8>(255U - right[1]),
        static_cast<guint8>(255U - right[2])};
    const Rgb inverted_top{
        static_cast<guint8>(255U - top[0]),
        static_cast<guint8>(255U - top[1]),
        static_cast<guint8>(255U - top[2])};
    const Rgb inverted_bottom{
        static_cast<guint8>(255U - bottom[0]),
        static_cast<guint8>(255U - bottom[1]),
        static_cast<guint8>(255U - bottom[2])};
    if (!wcam_app::toggle_color_inversion(processing, status)
        || !check_pixel_matches(sink, 20, 120, inverted_left, error)
        || !check_pixel_matches(sink, 299, 120, inverted_right, error)
        || !check_pixel_matches(sink, 160, 20, inverted_top, error)
        || !check_pixel_matches(sink, 160, 219, inverted_bottom, error)) {
        if (error.empty()) {
            error = status;
        }
        return false;
    }

    if (!wcam_app::toggle_color_inversion(processing, status)
        || !check_pixel_matches(sink, 20, 120, left, error)
        || !check_pixel_matches(sink, 299, 120, right, error)
        || !check_pixel_matches(sink, 160, 20, top, error)
        || !check_pixel_matches(sink, 160, 219, bottom, error)
        || !wcam_app::toggle_color_inversion(processing, status)
        || !check_pixel_matches(sink, 20, 120, inverted_left, error)
        || !check_pixel_matches(sink, 299, 120, inverted_right, error)
        || !check_pixel_matches(sink, 160, 20, inverted_top, error)
        || !check_pixel_matches(sink, 160, 219, inverted_bottom, error)) {
        if (error.empty()) {
            error = status;
        }
        return false;
    }

    if (!read_pixel_pair(sink, 20, 120, 299, 120, left, right, error)
        || !wcam_app::toggle_horizontal_flip(processing, status)
        || !check_pixel_matches(sink, 20, 120, right, error)
        || !wcam_app::toggle_horizontal_flip(processing, status)
        || !check_pixel_matches(sink, 20, 120, left, error)
        || !read_pixel_pair(sink, 160, 20, 160, 219, top, bottom, error)
        || !wcam_app::toggle_vertical_flip(processing, status)
        || !check_pixel_matches(sink, 160, 20, bottom, error)
        || !wcam_app::toggle_vertical_flip(processing, status)
        || !check_pixel_matches(sink, 160, 20, top, error)) {
        if (error.empty()) {
            error = status;
        }
        return false;
    }

    return true;
}

bool check_sample_dimensions(
    GstAppSink* sink,
    int expected_width,
    int expected_height,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    int last_width = 0;
    int last_height = 0;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }

        GstCaps* caps = gst_sample_get_caps(sample.get());
        const GstStructure* structure = caps != nullptr
            ? gst_caps_get_structure(caps, 0)
            : nullptr;
        int width = 0;
        int height = 0;
        if (structure == nullptr
            || !gst_structure_get_int(structure, "width", &width)
            || !gst_structure_get_int(structure, "height", &height)) {
            error = "The appsink frame did not have negotiated dimensions.";
            return false;
        }
        last_width = width;
        last_height = height;
        if (width == expected_width && height == expected_height) {
            return true;
        }
    }

    error = "Timed out waiting for " + std::to_string(expected_width) + "x"
        + std::to_string(expected_height) + " frames from appsink (last saw "
        + std::to_string(last_width) + "x" + std::to_string(last_height)
        + ").";
    return false;
}

bool check_viewport_geometry(
    GstPad* viewport_pad,
    int expected_x,
    int expected_y,
    int expected_width,
    int expected_height,
    std::string& error)
{
    gint xpos = 0;
    gint ypos = 0;
    gint width = 0;
    gint height = 0;
    g_object_get(
        viewport_pad,
        "xpos",
        &xpos,
        "ypos",
        &ypos,
        "width",
        &width,
        "height",
        &height,
        nullptr);
    if (xpos != expected_x || ypos != expected_y
        || width != expected_width || height != expected_height) {
        error = "The output viewport geometry is incorrect: got position="
            + std::to_string(xpos) + "," + std::to_string(ypos)
            + " and size=" + std::to_string(width) + "x"
            + std::to_string(height) + ".";
        return false;
    }
    return true;
}

bool check_caps_dimensions(
    GstElement* caps_filter,
    int expected_width,
    int expected_height,
    std::string& error)
{
    GstCaps* caps = nullptr;
    g_object_get(caps_filter, "caps", &caps, nullptr);
    const GstStructure* structure = caps != nullptr
        && gst_caps_get_size(caps) > 0
        ? gst_caps_get_structure(caps, 0)
        : nullptr;
    int width = 0;
    int height = 0;
    const bool matches = structure != nullptr
        && gst_structure_get_int(structure, "width", &width)
        && gst_structure_get_int(structure, "height", &height)
        && width == expected_width
        && height == expected_height;
    if (caps != nullptr) {
        gst_caps_unref(caps);
    }
    if (!matches) {
        error = "The viewport output caps are not "
            + std::to_string(expected_width)
            + "x" + std::to_string(expected_height) + ".";
        return false;
    }
    return true;
}

bool check_centered_black_borders(
    GstAppSink* sink,
    std::string& error)
{
    const gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < deadline) {
        const gint64 remaining = deadline - g_get_monotonic_time();
        SampleHandle sample(gst_app_sink_try_pull_sample(
            sink,
            static_cast<GstClockTime>(remaining) * GST_USECOND));
        if (!sample) {
            break;
        }

        GstCaps* caps = gst_sample_get_caps(sample.get());
        const GstStructure* structure = caps != nullptr
            ? gst_caps_get_structure(caps, 0)
            : nullptr;
        const gchar* format = structure != nullptr
            ? gst_structure_get_string(structure, "format")
            : nullptr;
        gint width = 0;
        gint height = 0;
        if (structure == nullptr || format == nullptr
            || std::string(format) != "RGBA"
            || !gst_structure_get_int(structure, "width", &width)
            || !gst_structure_get_int(structure, "height", &height)
            || width != 320 || height != 240) {
            error = "The preview frame did not have 320x240 RGBA caps.";
            return false;
        }
        GstBuffer* buffer = gst_sample_get_buffer(sample.get());
        GstMapInfo map = GST_MAP_INFO_INIT;
        if (buffer == nullptr || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
            error = "The preview frame could not be mapped for pixel checks.";
            return false;
        }
        if (map.size < 320 * 240 * 4) {
            gst_buffer_unmap(buffer, &map);
            error = "The preview frame is too small for 320x240 RGBA pixels.";
            return false;
        }

        const auto pixel_is = [&map](int x, int y, guint8 threshold) {
            const auto* pixel = map.data + y * 320 * 4 + x * 4;
            return pixel[0] >= threshold
                && pixel[1] >= threshold
                && pixel[2] >= threshold;
        };
        const bool borders_are_centered =
            !pixel_is(12, 120, 16)
            && pixel_is(18, 120, 240)
            && pixel_is(301, 120, 240)
            && !pixel_is(307, 120, 16)
            && !pixel_is(160, 8, 16)
            && pixel_is(160, 14, 240)
            && pixel_is(160, 225, 240)
            && !pixel_is(160, 231, 16);
        gst_buffer_unmap(buffer, &map);
        if (borders_are_centered) {
            return true;
        }
    }

    error = "The reduced white frame does not have evenly centered black "
        "borders.";
    return false;
}

}

int main(int argc, char* argv[])
{
    gst_init(&argc, &argv);
    std::atomic<GThread*> encoder_thread{nullptr};
    std::atomic<GThread*> decoder_thread{nullptr};
    PipelineHandle pipeline(gst_pipeline_new("video-processing-test"));
    if (!pipeline) {
        std::cerr << "Could not create the test pipeline.\n";
        return 1;
    }

    GstElement* source = gst_element_factory_make("videotestsrc", "test-source");
    GstElement* input_caps_filter =
        gst_element_factory_make("capsfilter", "test-input-caps");
    GstElement* input_converter =
        gst_element_factory_make("videoconvert", "test-input-converter");
    GstElement* sink_element = gst_element_factory_make("appsink", "test-sink");
    if (source == nullptr || input_caps_filter == nullptr
        || input_converter == nullptr || sink_element == nullptr) {
        std::cerr << "A required videotestsrc, capsfilter, videoconvert, or "
            "appsink plugin is missing.\n";
        if (source != nullptr) {
            gst_object_unref(source);
        }
        if (input_caps_filter != nullptr) {
            gst_object_unref(input_caps_filter);
        }
        if (input_converter != nullptr) {
            gst_object_unref(input_converter);
        }
        if (sink_element != nullptr) {
            gst_object_unref(sink_element);
        }
        return 1;
    }

    GstCaps* input_caps = gst_caps_new_simple(
        "video/x-raw",
        "width",
        G_TYPE_INT,
        320,
        "height",
        G_TYPE_INT,
        240,
        "framerate",
        GST_TYPE_FRACTION,
        30,
        1,
        nullptr);
    if (input_caps == nullptr) {
        std::cerr << "Could not create test input caps.\n";
        gst_object_unref(source);
        gst_object_unref(input_caps_filter);
        gst_object_unref(input_converter);
        gst_object_unref(sink_element);
        return 1;
    }
    g_object_set(input_caps_filter, "caps", input_caps, nullptr);
    gst_caps_unref(input_caps);
    g_object_set(source, "pattern", 10, "is-live", TRUE, nullptr);
    g_object_set(sink_element, "sync", FALSE, "max-buffers", 4, "drop", TRUE, nullptr);
    GstCaps* sink_caps = gst_caps_new_simple(
        "video/x-raw",
        "format",
        G_TYPE_STRING,
        "RGBA",
        nullptr);
    if (sink_caps == nullptr) {
        std::cerr << "Could not create RGBA test sink caps.\n";
        gst_object_unref(source);
        gst_object_unref(input_caps_filter);
        gst_object_unref(input_converter);
        gst_object_unref(sink_element);
        return 1;
    }
    g_object_set(sink_element, "caps", sink_caps, nullptr);
    gst_caps_unref(sink_caps);

    GstBin* bin = GST_BIN(pipeline.get());
    if (!gst_bin_add(bin, source)
        || !gst_bin_add(bin, input_caps_filter)
        || !gst_bin_add(bin, input_converter)
        || !gst_bin_add(bin, sink_element)) {
        std::cerr << "Could not add test elements to the pipeline.\n";
        return 1;
    }
    if (!gst_element_link(source, input_caps_filter)
        || !gst_element_link(input_caps_filter, input_converter)) {
        std::cerr << "Could not link the test source and input converter.\n";
        return 1;
    }

    wcam_app::PreviewProcessingElements processing;
    std::string error;
    if (!wcam_app::append_preview_processing_chain(
            bin,
            input_converter,
            sink_element,
            {},
            true,
            processing,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    GstElement* encoder = gst_bin_get_by_name(bin, "h264-encoder");
    GstElement* decoder = gst_bin_get_by_name(bin, "h264-decoder");
    GstPad* encoder_sink = encoder != nullptr
        ? gst_element_get_static_pad(encoder, "sink")
        : nullptr;
    GstPad* decoder_sink = decoder != nullptr
        ? gst_element_get_static_pad(decoder, "sink")
        : nullptr;
    if (encoder == nullptr || decoder == nullptr
        || encoder_sink == nullptr || decoder_sink == nullptr) {
        std::cerr << "The H.264 encoder or decoder is missing a sink pad.\n";
        if (encoder_sink != nullptr) {
            gst_object_unref(encoder_sink);
        }
        if (decoder_sink != nullptr) {
            gst_object_unref(decoder_sink);
        }
        if (encoder != nullptr) {
            gst_object_unref(encoder);
        }
        if (decoder != nullptr) {
            gst_object_unref(decoder);
        }
        return 1;
    }
    const gulong encoder_probe = gst_pad_add_probe(
        encoder_sink,
        GST_PAD_PROBE_TYPE_BUFFER,
        capture_stream_thread,
        &encoder_thread,
        nullptr);
    const gulong decoder_probe = gst_pad_add_probe(
        decoder_sink,
        GST_PAD_PROBE_TYPE_BUFFER,
        capture_stream_thread,
        &decoder_thread,
        nullptr);
    gst_object_unref(encoder_sink);
    gst_object_unref(decoder_sink);
    gst_object_unref(encoder);
    gst_object_unref(decoder);
    if (encoder_probe == 0 || decoder_probe == 0) {
        std::cerr << "Could not observe the H.264 encoder/decoder threads.\n";
        return 1;
    }

    GstElementFactory* inverter_factory =
        gst_element_factory_find("frei0r-filter-invert0r");
    const bool inverter_plugin_available = inverter_factory != nullptr;
    if (inverter_factory != nullptr) {
        gst_object_unref(inverter_factory);
    }
    if (inverter_plugin_available && !processing.inversion_available) {
        std::cerr << "The available Frei0r inversion element was not created.\n";
        return 1;
    }

    if (gst_element_set_state(pipeline.get(), GST_STATE_PLAYING)
        == GST_STATE_CHANGE_FAILURE) {
        std::cerr << "Could not start the test pipeline.\n";
        return 1;
    }

    auto* sink = GST_APP_SINK(sink_element);
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "Initial stream: " << error << '\n';
        return 1;
    }
    const GThread* encoder_stream_thread =
        encoder_thread.load(std::memory_order_relaxed);
    const GThread* decoder_stream_thread =
        decoder_thread.load(std::memory_order_relaxed);
    if (encoder_stream_thread == nullptr || decoder_stream_thread == nullptr
        || encoder_stream_thread == decoder_stream_thread) {
        std::cerr << "The H.264 encoder and decoder did not run in "
            "separate GStreamer queue threads.\n";
        return 1;
    }
    GstElement* h264_decoder = gst_bin_get_by_name(bin, "h264-decoder");
    GstPad* h264_input = h264_decoder != nullptr
        ? gst_element_get_static_pad(h264_decoder, "sink")
        : nullptr;
    GstCaps* encoded_caps = h264_input != nullptr
        ? gst_pad_get_current_caps(h264_input)
        : nullptr;
    const GstStructure* encoded_structure = encoded_caps != nullptr
        && gst_caps_get_size(encoded_caps) > 0
        ? gst_caps_get_structure(encoded_caps, 0)
        : nullptr;
    const bool encoded_as_h264 = encoded_structure != nullptr
        && gst_structure_has_name(encoded_structure, "video/x-h264");
    if (encoded_caps != nullptr) {
        gst_caps_unref(encoded_caps);
    }
    if (h264_input != nullptr) {
        gst_object_unref(h264_input);
    }
    if (h264_decoder != nullptr) {
        gst_object_unref(h264_decoder);
    }
    if (!encoded_as_h264) {
        std::cerr << "The decoder did not receive negotiated H.264 video.\n";
        return 1;
    }
    SampleHandle original_sample(gst_app_sink_try_pull_sample(
        sink,
        3 * GST_SECOND));
    if (!original_sample) {
        std::cerr << "Could not capture the original test frame.\n";
        return 1;
    }
    Rgb original_left{};
    Rgb original_left_crop{};
    Rgb original_right{};
    Rgb original_right_crop{};
    Rgb original_top{};
    Rgb original_top_crop{};
    Rgb original_bottom{};
    Rgb original_bottom_crop{};
    if (!read_pixel(
            original_sample.get(),
            0,
            120,
            original_left,
            error)
        || !read_pixel(
            original_sample.get(),
            14,
            120,
            original_left_crop,
            error)
        || !read_pixel(
            original_sample.get(),
            319,
            120,
            original_right,
            error)
        || !read_pixel(
            original_sample.get(),
            305,
            120,
            original_right_crop,
            error)
        || !read_pixel(
            original_sample.get(),
            160,
            0,
            original_top,
            error)
        || !read_pixel(
            original_sample.get(),
            160,
            11,
            original_top_crop,
            error)
        || !read_pixel(
            original_sample.get(),
            160,
            239,
            original_bottom,
            error)
        || !read_pixel(
            original_sample.get(),
            160,
            228,
            original_bottom_crop,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }

    std::string status;
    if (!wcam_app::adjust_output_scale(
            processing,
            1,
            status,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "After scale-up: " << error << '\n';
        return 1;
    }
    if (!check_centered_zoom_in(
            sink,
            original_left,
            original_left_crop,
            original_right,
            original_right_crop,
            original_top,
            original_top_crop,
            original_bottom,
            original_bottom_crop,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_caps_dimensions(
            processing.scale_caps_filter,
            320,
            240,
            error)
        || !check_viewport_geometry(
            processing.viewport_sink_pad,
            -16,
            -12,
            352,
            264,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }

    g_object_set(source, "pattern", 3, nullptr);
    if (!wcam_app::adjust_output_scale(
            processing,
            -1,
            status,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "After resetting scale: " << error << '\n';
        return 1;
    }
    if (!check_caps_dimensions(
            processing.scale_caps_filter,
            320,
            240,
            error)
        || !check_viewport_geometry(
            processing.viewport_sink_pad,
            0,
            0,
            320,
            240,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }

    if (!wcam_app::adjust_output_scale(
            processing,
            -1,
            status,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "After scale-down: " << error << '\n';
        return 1;
    }
    if (!check_caps_dimensions(
            processing.scale_caps_filter,
            320,
            240,
            error)
        || !check_viewport_geometry(
            processing.viewport_sink_pad,
            15,
            11,
            290,
            218,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_centered_black_borders(sink, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!wcam_app::adjust_output_scale(
            processing,
            1,
            status,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "After scale reset: " << error << '\n';
        return 1;
    }
    if (!check_caps_dimensions(
            processing.scale_caps_filter,
            320,
            240,
            error)
        || !check_viewport_geometry(
            processing.viewport_sink_pad,
            0,
            0,
            320,
            240,
            error)) {
        std::cerr << error << '\n';
        return 1;
    }

    if (processing.flip_available) {
        if (!wcam_app::toggle_horizontal_flip(processing, status)
            || !wcam_app::toggle_vertical_flip(processing, status)
            || !wcam_app::toggle_horizontal_flip(processing, status)
            || !wcam_app::toggle_vertical_flip(processing, status)) {
            std::cerr << status << '\n';
            return 1;
        }
    }
    if (processing.inversion_available) {
        if (!wcam_app::toggle_color_inversion(processing, status)) {
            std::cerr << status << '\n';
            return 1;
        }
        if (!check_sample_dimensions(sink, 320, 240, error)) {
            std::cerr << "After inversion enable: " << error << '\n';
            return 1;
        }
        if (!check_center_pixel(sink, false, error)) {
            std::cerr << error << '\n';
            return 1;
        }

        if (!wcam_app::toggle_color_inversion(processing, status)) {
            std::cerr << status << '\n';
            return 1;
        }
        if (!check_center_pixel(sink, true, error)) {
            std::cerr << error << '\n';
            return 1;
        }

    }
    if (!check_sample_dimensions(sink, 320, 240, error)) {
        std::cerr << "After transform toggles: " << error << '\n';
        return 1;
    }

    if (!run_live_flip_inversion_checks(error)) {
        std::cerr << error << '\n';
        return 1;
    }

    std::cout << "Video processing tests passed.\n";
    return 0;
}
