#include "wcam_app/video_preview.hpp"

#include <gst/gst.h>

#include <csignal>
#include <memory>
#include <string>

namespace {

volatile std::sig_atomic_t stop_requested = 0;

void handle_interrupt(int)
{
    stop_requested = 1;
}

struct PipelineDeleter {
    void operator()(GstElement* pipeline) const noexcept
    {
        if (pipeline != nullptr) {
            gst_element_set_state(pipeline, GST_STATE_NULL);
            gst_object_unref(pipeline);
        }
    }
};

struct BusDeleter {
    void operator()(GstBus* bus) const noexcept
    {
        if (bus != nullptr) {
            gst_object_unref(bus);
        }
    }
};

struct MessageDeleter {
    void operator()(GstMessage* message) const noexcept
    {
        if (message != nullptr) {
            gst_message_unref(message);
        }
    }
};

using ElementHandle = wcam_app::CameraSourceElement;
using PipelineHandle = std::unique_ptr<GstElement, PipelineDeleter>;
using BusHandle = std::unique_ptr<GstBus, BusDeleter>;
using MessageHandle = std::unique_ptr<GstMessage, MessageDeleter>;

struct SignalHandlerGuard {
    using Handler = void (*)(int);

    Handler previous;

    ~SignalHandlerGuard()
    {
        if (previous != SIG_ERR) {
            std::signal(SIGINT, previous);
        }
    }
};

bool add_element(GstBin* bin, ElementHandle& element)
{
    if (!gst_bin_add(bin, element.get())) {
        return false;
    }
    element.release();
    return true;
}

const char* select_video_sink_factory()
{
    const gchar* display = g_getenv("DISPLAY");
    if (display != nullptr && display[0] != '\0') {
        return "ximagesink";
    }

    const gchar* wayland_display = g_getenv("WAYLAND_DISPLAY");
    if (wayland_display != nullptr && wayland_display[0] != '\0') {
        return "waylandsink";
    }

    return "autovideosink";
}

void on_decode_pad_added(
    GstElement*,
    GstPad* source_pad,
    gpointer converter_data)
{
    GstCaps* caps = gst_pad_get_current_caps(source_pad);
    if (caps == nullptr) {
        caps = gst_pad_query_caps(source_pad, nullptr);
    }
    if (caps == nullptr
        || gst_caps_is_any(caps)
        || gst_caps_is_empty(caps)
        || gst_caps_get_size(caps) == 0) {
        if (caps != nullptr) {
            gst_caps_unref(caps);
        }
        return;
    }

    const GstStructure* structure = gst_caps_get_structure(caps, 0);
    if (structure == nullptr) {
        gst_caps_unref(caps);
        return;
    }
    const gchar* media_type = gst_structure_get_name(structure);
    const bool is_video = g_str_has_prefix(media_type, "video/");
    gst_caps_unref(caps);
    if (!is_video) {
        return;
    }

    auto* converter = GST_ELEMENT(converter_data);
    GstPad* converter_sink = gst_element_get_static_pad(converter, "sink");
    if (converter_sink == nullptr) {
        return;
    }

    if (!gst_pad_is_linked(converter_sink)) {
        const GstPadLinkReturn result = gst_pad_link(source_pad, converter_sink);
        if (result != GST_PAD_LINK_OK) {
            g_warning("Could not link decoded camera video to videoconvert: %s",
                gst_pad_link_get_name(result));
        }
    }
    gst_object_unref(converter_sink);
}

std::string describe_gstreamer_error(GstMessage* message)
{
    GError* gst_error = nullptr;
    gchar* debug = nullptr;
    gst_message_parse_error(message, &gst_error, &debug);

    std::string description = "GStreamer preview failed";
    if (gst_error != nullptr) {
        description += ": ";
        description += gst_error->message;
        g_error_free(gst_error);
    }
    if (debug != nullptr && debug[0] != '\0') {
        description += " (";
        description += debug;
        description += ')';
    }
    g_free(debug);
    return description;
}

}

bool wcam_app::run_video_preview(
    CameraSourceElement source,
    CameraSourceCaps resolution_caps,
    const PreviewTransforms& transforms,
    std::string& error)
{
    error.clear();
    if (!source) {
        error = "No camera source element was provided.";
        return false;
    }

    PipelineHandle pipeline(gst_pipeline_new("wcam-preview"));
    if (!pipeline) {
        error = "GStreamer could not create the preview pipeline.";
        return false;
    }

    const bool resolution_requested = static_cast<bool>(resolution_caps);
    bool jpeg_input = false;
    if (resolution_requested) {
        if (gst_caps_is_empty(resolution_caps.get())
            || gst_caps_is_any(resolution_caps.get())
            || gst_caps_get_size(resolution_caps.get()) == 0) {
            error = "The requested camera resolution produced invalid caps.";
            return false;
        }

        const GstStructure* structure =
            gst_caps_get_structure(resolution_caps.get(), 0);
        const gchar* media_type = structure != nullptr
            ? gst_structure_get_name(structure)
            : nullptr;
        if (media_type == nullptr) {
            error = "The requested camera resolution has no media type.";
            return false;
        }
        if (g_str_equal(media_type, "image/jpeg")) {
            jpeg_input = true;
        } else if (!g_str_equal(media_type, "video/x-raw")) {
            error = "Unsupported camera input format for the requested resolution: "
                + std::string(media_type) + ".";
            return false;
        }
    }

    const char* decoder_factory = resolution_requested
        ? (jpeg_input ? "jpegdec" : nullptr)
        : "decodebin";
    ElementHandle decoder;
    if (decoder_factory != nullptr) {
        decoder.reset(gst_element_factory_make(decoder_factory, "camera-decoder"));
        if (!decoder) {
            error = "GStreamer could not create the '" + std::string(decoder_factory)
                + "' element.";
            return false;
        }
    }

    ElementHandle caps_filter;
    if (resolution_requested) {
        caps_filter.reset(
            gst_element_factory_make("capsfilter", "camera-resolution"));
        if (!caps_filter) {
            error = "GStreamer could not create the 'capsfilter' element.";
            return false;
        }
        g_object_set(
            caps_filter.get(),
            "caps",
            resolution_caps.get(),
            nullptr);
    }
    ElementHandle converter(
        gst_element_factory_make("videoconvert", "camera-converter"));
    if (!converter) {
        error = "GStreamer could not create the 'videoconvert' element.";
        return false;
    }
    ElementHandle flip;
    if (transforms.flip_vertically || transforms.flip_horizontally) {
        flip.reset(gst_element_factory_make("videoflip", "camera-flip"));
        if (!flip) {
            error = "GStreamer could not create the 'videoflip' element. "
                "Install the GStreamer good plugins (run 'make setup').";
            return false;
        }

        const gint method = transforms.flip_vertically
            && transforms.flip_horizontally
            ? 2
            : (transforms.flip_horizontally ? 4 : 5);
        g_object_set(flip.get(), "method", method, nullptr);
    }

    ElementHandle invert_caps_filter;
    ElementHandle inverter;
    ElementHandle output_converter;
    if (transforms.invert) {
        invert_caps_filter.reset(
            gst_element_factory_make("capsfilter", "invert-rgba-format"));
        if (!invert_caps_filter) {
            error = "GStreamer could not create the 'capsfilter' element.";
            return false;
        }
        GstCaps* rgba_caps = gst_caps_new_simple(
            "video/x-raw",
            "format",
            G_TYPE_STRING,
            "RGBA",
            nullptr);
        if (rgba_caps == nullptr) {
            error = "GStreamer could not create RGBA caps for color inversion.";
            return false;
        }
        g_object_set(invert_caps_filter.get(), "caps", rgba_caps, nullptr);
        gst_caps_unref(rgba_caps);

        inverter.reset(
            gst_element_factory_make("frei0r-filter-invert0r", "color-inverter"));
        if (!inverter) {
            error = "GStreamer could not create the "
                "'frei0r-filter-invert0r' element. Install "
                "'gstreamer1.0-plugins-bad' and 'frei0r-plugins' "
                "(run 'make setup').";
            return false;
        }

        output_converter.reset(
            gst_element_factory_make("videoconvert", "output-converter"));
        if (!output_converter) {
            error = "GStreamer could not create the output 'videoconvert' element.";
            return false;
        }
    }

    const char* sink_factory = select_video_sink_factory();
    ElementHandle sink(gst_element_factory_make(sink_factory, "preview-sink"));
    if (!sink && std::string(sink_factory) != "autovideosink") {
        sink_factory = "autovideosink";
        sink.reset(gst_element_factory_make(sink_factory, "preview-sink"));
    }
    if (!sink) {
        error = "GStreamer could not create the '" + std::string(sink_factory)
            + "' element.";
        return false;
    }
    g_print("Using GStreamer video sink: %s\n", sink_factory);

    GstElement* source_element = source.get();
    GstElement* caps_filter_element = caps_filter.get();
    GstElement* decoder_element = decoder.get();
    GstElement* converter_element = converter.get();
    GstElement* flip_element = flip.get();
    GstElement* invert_caps_filter_element = invert_caps_filter.get();
    GstElement* inverter_element = inverter.get();
    GstElement* output_converter_element = output_converter.get();
    GstElement* sink_element = sink.get();
    GstBin* bin = GST_BIN(pipeline.get());
    if (!add_element(bin, source)
        || (caps_filter && !add_element(bin, caps_filter))
        || (decoder && !add_element(bin, decoder))
        || !add_element(bin, converter)
        || (flip && !add_element(bin, flip))
        || (invert_caps_filter && !add_element(bin, invert_caps_filter))
        || (inverter && !add_element(bin, inverter))
        || (output_converter && !add_element(bin, output_converter))
        || !add_element(bin, sink)) {
        error = "GStreamer could not add an element to the preview pipeline.";
        return false;
    }

    GstElement* input_tail = source_element;
    if (caps_filter_element != nullptr) {
        if (!gst_element_link(source_element, caps_filter_element)) {
            error = "GStreamer could not link the camera source to capsfilter.";
            return false;
        }
        input_tail = caps_filter_element;
    }

    if (decoder_element != nullptr) {
        if (!gst_element_link(input_tail, decoder_element)) {
            error = "GStreamer could not link the camera input to "
                + std::string(decoder_factory) + ".";
            return false;
        }
        if (jpeg_input) {
            if (!gst_element_link(decoder_element, converter_element)) {
                error = "GStreamer could not link jpegdec to videoconvert.";
                return false;
            }
        } else {
            g_signal_connect(
                decoder_element,
                "pad-added",
                G_CALLBACK(on_decode_pad_added),
                converter_element);
        }
    } else if (!gst_element_link(input_tail, converter_element)) {
        error = "GStreamer could not link raw camera video to videoconvert.";
        return false;
    }
    GstElement* output_tail = converter_element;
    if (flip_element != nullptr) {
        if (!gst_element_link(output_tail, flip_element)) {
            error = "GStreamer could not link videoconvert to videoflip.";
            return false;
        }
        output_tail = flip_element;
    }
    if (inverter_element != nullptr) {
        if (!gst_element_link(output_tail, invert_caps_filter_element)) {
            error = "GStreamer could not link the preview to the RGBA capsfilter.";
            return false;
        }
        if (!gst_element_link(
                invert_caps_filter_element,
                inverter_element)) {
            error = "GStreamer could not link the RGBA capsfilter to "
                "frei0r-filter-invert0r.";
            return false;
        }
        if (!gst_element_link(inverter_element, output_converter_element)) {
            error = "GStreamer could not link frei0r-filter-invert0r to "
                "videoconvert.";
            return false;
        }
        output_tail = output_converter_element;
    }
    if (!gst_element_link(output_tail, sink_element)) {
        error = "GStreamer could not link the processed preview to the video sink.";
        return false;
    }

    BusHandle bus(gst_element_get_bus(pipeline.get()));
    if (!bus) {
        error = "GStreamer could not get the preview pipeline bus.";
        return false;
    }

    stop_requested = 0;
    const SignalHandlerGuard signal_guard{std::signal(SIGINT, handle_interrupt)};
    if (signal_guard.previous == SIG_ERR) {
        error = "Could not install the Ctrl+C handler for the preview.";
        return false;
    }

    if (gst_element_set_state(pipeline.get(), GST_STATE_PLAYING)
        == GST_STATE_CHANGE_FAILURE) {
        MessageHandle message(gst_bus_timed_pop_filtered(
            bus.get(),
            GST_SECOND,
            GST_MESSAGE_ERROR));
        error = message
            ? describe_gstreamer_error(message.get())
            : "GStreamer could not start the preview pipeline.";
        return false;
    }

    while (!stop_requested) {
        MessageHandle message(gst_bus_timed_pop_filtered(
            bus.get(),
            200 * GST_MSECOND,
            static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS)));
        if (!message) {
            continue;
        }

        if (GST_MESSAGE_TYPE(message.get()) == GST_MESSAGE_ERROR) {
            error = describe_gstreamer_error(message.get());
            return false;
        }
        if (GST_MESSAGE_TYPE(message.get()) == GST_MESSAGE_EOS) {
            break;
        }
    }

    return true;
}
