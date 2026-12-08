#include "wcam_app/video_processing.hpp"

#include <gst/gst.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace {

using ElementHandle = wcam_app::CameraSourceElement;

bool add_element(GstBin* bin, ElementHandle& element)
{
    if (!gst_bin_add(bin, element.get())) {
        return false;
    }
    element.release();
    return true;
}

bool set_flip_method(
    wcam_app::PreviewProcessingElements& elements,
    std::string& status)
{
    if (elements.flip == nullptr) {
        status = "Flipping is unavailable: the GStreamer videoflip plugin "
            "is not installed.";
        return false;
    }

    const gint method = elements.flip_vertically
            && elements.flip_horizontally
        ? 2
        : (elements.flip_horizontally
                ? 4
                : (elements.flip_vertically ? 5 : 0));
    g_object_set(elements.flip, "method", method, nullptr);
    if (method == 2) {
        status = "Both flips enabled (180-degree rotation).";
    } else if (method == 4) {
        status = "Horizontal flip enabled.";
    } else if (method == 5) {
        status = "Vertical flip enabled.";
    } else {
        status = "Flips disabled.";
    }
    return true;
}

int even_dimension(double scaled_dimension)
{
    const long rounded = std::lround(scaled_dimension);
    const long lower_even = rounded - (rounded % 2);
    const long upper_even = lower_even + 2;
    const long nearest_even =
        std::abs(scaled_dimension - static_cast<double>(lower_even))
            <= std::abs(scaled_dimension - static_cast<double>(upper_even))
        ? lower_even
        : upper_even;
    return static_cast<int>(std::max(2L, nearest_even));
}

bool select_inversion_branch(
    wcam_app::PreviewProcessingElements& elements,
    bool inversion_enabled,
    bool wait_for_caps,
    std::string& error)
{
    if (inversion_enabled) {
        g_object_set(elements.inversion_valve, "drop", FALSE, nullptr);
        if (wait_for_caps) {
            GstPad* inverter_sink =
                gst_element_get_static_pad(elements.inverter, "sink");
            if (inverter_sink == nullptr) {
                g_object_set(elements.inversion_valve, "drop", TRUE, nullptr);
                error = "GStreamer could not access the color inverter input.";
                return false;
            }

            const gint64 deadline =
                g_get_monotonic_time() + G_USEC_PER_SEC;
            bool rgba_caps_negotiated = false;
            while (g_get_monotonic_time() < deadline) {
                GstCaps* caps = gst_pad_get_current_caps(inverter_sink);
                if (caps != nullptr && gst_caps_get_size(caps) > 0) {
                    const GstStructure* structure =
                        gst_caps_get_structure(caps, 0);
                    const gchar* format = structure != nullptr
                        ? gst_structure_get_string(structure, "format")
                        : nullptr;
                    rgba_caps_negotiated =
                        format != nullptr && std::string(format) == "RGBA";
                    gst_caps_unref(caps);
                    break;
                }
                if (caps != nullptr) {
                    gst_caps_unref(caps);
                }
                g_usleep(10 * 1000);
            }
            gst_object_unref(inverter_sink);
            if (!rgba_caps_negotiated) {
                g_object_set(
                    elements.inversion_valve,
                    "drop",
                    TRUE,
                    nullptr);
                error = "GStreamer did not negotiate RGBA input for color "
                    "inversion.";
                return false;
            }
        }
    }

    const char* pad_name = inversion_enabled ? "sink_1" : "sink_0";
    GstPad* pad = gst_element_get_static_pad(
        elements.inversion_selector,
        pad_name);
    if (pad == nullptr) {
        if (inversion_enabled) {
            g_object_set(elements.inversion_valve, "drop", TRUE, nullptr);
        }
        error = "GStreamer could not find the requested input-selector pad.";
        return false;
    }

    g_object_set(elements.inversion_selector, "active-pad", pad, nullptr);
    gst_object_unref(pad);
    if (!inversion_enabled) {
        g_object_set(elements.inversion_valve, "drop", TRUE, nullptr);
    }
    return true;
}

}

bool wcam_app::append_preview_processing_chain(
    GstBin* bin,
    GstElement* input,
    GstElement* output,
    const PreviewTransforms& transforms,
    bool interactive_controls,
    PreviewProcessingElements& elements,
    std::string& error,
    WebRtcStreamElements* web_stream)
{
    error.clear();
    elements = {};
    if (web_stream != nullptr) {
        *web_stream = {};
    }
    elements.flip_horizontally = transforms.flip_horizontally;
    elements.flip_vertically = transforms.flip_vertically;
    elements.invert = transforms.invert;
    if (bin == nullptr || input == nullptr
        || (output == nullptr && web_stream == nullptr)) {
        error = "A pipeline bin, input element, and at least one output are "
            "required for video processing.";
        return false;
    }

    const bool need_flip = interactive_controls
        || transforms.flip_vertically || transforms.flip_horizontally;
    GstElementFactory* flip_factory =
        need_flip ? gst_element_factory_find("videoflip") : nullptr;
    ElementHandle flip;
    if (flip_factory != nullptr) {
        gst_object_unref(flip_factory);
        flip.reset(gst_element_factory_make("videoflip", "camera-flip"));
    }
    if (!flip && (transforms.flip_vertically || transforms.flip_horizontally)) {
        error = "GStreamer could not create the 'videoflip' element. "
            "Install the GStreamer good plugins (run 'make setup').";
        return false;
    }
    elements.flip_available = static_cast<bool>(flip);
    if (flip) {
        const gint method = transforms.flip_vertically
                && transforms.flip_horizontally
            ? 2
            : (transforms.flip_horizontally
                    ? 4
                    : (transforms.flip_vertically ? 5 : 0));
        g_object_set(flip.get(), "method", method, nullptr);
    }

    const bool need_inverter = interactive_controls || transforms.invert;
    GstElementFactory* inverter_factory = need_inverter
        ? gst_element_factory_find("frei0r-filter-invert0r")
        : nullptr;
    ElementHandle inverter;
    if (inverter_factory != nullptr) {
        gst_object_unref(inverter_factory);
        inverter.reset(
            gst_element_factory_make("frei0r-filter-invert0r", "color-inverter"));
    }
    if (!inverter && transforms.invert) {
        error = "GStreamer could not create the "
            "'frei0r-filter-invert0r' element. Install "
            "'gstreamer1.0-plugins-bad' and 'frei0r-plugins' "
            "(run 'make setup').";
        return false;
    }

    const bool interactive_inversion = interactive_controls
        && static_cast<bool>(inverter);
    ElementHandle tee;
    ElementHandle inversion_input_converter;
    ElementHandle raw_queue;
    ElementHandle valve;
    ElementHandle effect_queue;
    ElementHandle rgba_caps_filter;
    ElementHandle effect_converter;
    ElementHandle selector;
    if (inverter) {
        rgba_caps_filter.reset(
            gst_element_factory_make("capsfilter", "invert-rgba-format"));
        if (!rgba_caps_filter) {
            error = "GStreamer could not create the RGBA 'capsfilter' element.";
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
        g_object_set(rgba_caps_filter.get(), "caps", rgba_caps, nullptr);
        gst_caps_unref(rgba_caps);
    }
    if (inverter) {
        elements.inversion_available = true;
    }
    if (interactive_inversion) {
        inversion_input_converter.reset(
            gst_element_factory_make("videoconvert", "inversion-input-converter"));
        tee.reset(gst_element_factory_make("tee", "inversion-tee"));
        raw_queue.reset(gst_element_factory_make("queue", "raw-video-queue"));
        valve.reset(gst_element_factory_make("valve", "inversion-valve"));
        effect_queue.reset(
            gst_element_factory_make("queue", "inversion-video-queue"));
        effect_converter.reset(
            gst_element_factory_make("videoconvert", "inversion-output-converter"));
        selector.reset(
            gst_element_factory_make("input-selector", "inversion-selector"));
        if (!inversion_input_converter || !tee || !raw_queue || !valve || !effect_queue
            || !effect_converter || !selector) {
            error = "GStreamer could not create the elements required for "
                "interactive color inversion.";
            return false;
        }

        GObjectClass* valve_class = G_OBJECT_GET_CLASS(valve.get());
        if (g_object_class_find_property(valve_class, "drop-mode") != nullptr) {
            g_object_set(valve.get(), "drop-mode", 1, nullptr);
        }
        g_object_set(valve.get(), "drop", !transforms.invert, nullptr);
    }

    ElementHandle viewport_compositor;
    if (interactive_controls) {
        viewport_compositor.reset(
            gst_element_factory_make("compositor", "output-viewport"));
        if (!viewport_compositor) {
            error = "GStreamer could not create the 'compositor' element for "
                "centered output scaling.";
            return false;
        }
        g_object_set(viewport_compositor.get(), "background", 1, nullptr);
    }

    ElementHandle scale_caps_filter(
        gst_element_factory_make("capsfilter", "output-scale-caps"));
    if (!scale_caps_filter) {
        error = "GStreamer could not create the output scaling 'capsfilter'.";
        return false;
    }
    GstCaps* raw_video_caps = gst_caps_new_empty_simple("video/x-raw");
    if (raw_video_caps == nullptr) {
        error = "GStreamer could not create raw-video output caps.";
        return false;
    }
    g_object_set(scale_caps_filter.get(), "caps", raw_video_caps, nullptr);
    gst_caps_unref(raw_video_caps);

    ElementHandle encoder_input_converter(
        gst_element_factory_make("videoconvert", "encoder-input-converter"));
    if (!encoder_input_converter) {
        error = "GStreamer could not create the encoder input 'videoconvert' "
            "element.";
        return false;
    }

    ElementHandle web_encoder_caps_filter;
    if (web_stream != nullptr) {
        web_encoder_caps_filter.reset(
            gst_element_factory_make("capsfilter", "web-encoder-i420-format"));
        if (!web_encoder_caps_filter) {
            error = "GStreamer could not create the WebRTC encoder capsfilter.";
            return false;
        }
        GstCaps* encoder_caps = gst_caps_new_simple(
            "video/x-raw",
            "format",
            G_TYPE_STRING,
            "I420",
            nullptr);
        if (encoder_caps == nullptr) {
            error = "GStreamer could not create I420 caps for WebRTC encoding.";
            return false;
        }
        g_object_set(
            web_encoder_caps_filter.get(),
            "caps",
            encoder_caps,
            nullptr);
        gst_caps_unref(encoder_caps);
    }

    ElementHandle encoder_queue(
        gst_element_factory_make("queue", "pre-encoder-queue"));
    ElementHandle encoder(gst_element_factory_make("x264enc", "h264-encoder"));
    if (!encoder) {
        error = "GStreamer could not create the 'x264enc' element. Install "
            "'gstreamer1.0-plugins-ugly' (run 'make setup').";
        return false;
    }
    gst_util_set_object_arg(G_OBJECT(encoder.get()), "speed-preset", "ultrafast");
    gst_util_set_object_arg(G_OBJECT(encoder.get()), "tune", "zerolatency");
    g_object_set(encoder.get(), "bitrate", 2000u, nullptr);

    ElementHandle parser(gst_element_factory_make("h264parse", "h264-parser"));
    if (!parser) {
        error = "GStreamer could not create the 'h264parse' element. Install "
            "'gstreamer1.0-plugins-bad' (run 'make setup').";
        return false;
    }
    ElementHandle decoder;
    ElementHandle decoder_queue;
    ElementHandle display_converter;
    if (output != nullptr) {
        decoder.reset(
            gst_element_factory_make("avdec_h264", "h264-decoder"));
        if (!decoder) {
            error = "GStreamer could not create the 'avdec_h264' element. "
                "Install 'gstreamer1.0-libav' (run 'make setup').";
            return false;
        }
        decoder_queue.reset(
            gst_element_factory_make("queue", "pre-decoder-queue"));
        display_converter.reset(
            gst_element_factory_make("videoconvert", "display-converter"));
        if (!decoder_queue || !display_converter) {
            error = "GStreamer could not create the local display elements.";
            return false;
        }
    }
    ElementHandle encoded_tee;
    ElementHandle web_queue;
    ElementHandle web_valve;
    ElementHandle h264_payloader;
    ElementHandle webrtc;
    if (web_stream != nullptr) {
        if (output != nullptr) {
            encoded_tee.reset(
                gst_element_factory_make("tee", "h264-output-tee"));
        }
        web_queue.reset(gst_element_factory_make("queue", "web-stream-queue"));
        web_valve.reset(gst_element_factory_make("valve", "web-stream-valve"));
        h264_payloader.reset(
            gst_element_factory_make("rtph264pay", "web-h264-payloader"));
        webrtc.reset(gst_element_factory_make("webrtcbin", "web-rtc"));
        if ((output != nullptr && !encoded_tee) || !web_queue || !web_valve
            || !h264_payloader || !webrtc) {
            error = "GStreamer could not create the WebRTC stream elements. "
                "Install 'gstreamer1.0-plugins-bad' and "
                "'gstreamer1.0-nice' (run 'make setup').";
            return false;
        }
        g_object_set(web_valve.get(), "drop", TRUE, nullptr);
        g_object_set(
            h264_payloader.get(),
            "pt",
            96,
            "config-interval",
            -1,
            nullptr);
        web_stream->webrtc = webrtc.get();
        web_stream->valve = web_valve.get();
        web_stream->payloader = h264_payloader.get();
    }
    if (!encoder_queue) {
        error = "GStreamer could not create the elements required for the "
            "H.264 processing pipeline.";
        return false;
    }

    GstElement* rgba_caps_filter_element = rgba_caps_filter.get();
    GstElement* inversion_input_converter_element =
        inversion_input_converter.get();
    GstElement* encoder_input_converter_element =
        encoder_input_converter.get();
    GstElement* web_encoder_caps_filter_element =
        web_encoder_caps_filter.get();
    GstElement* encoder_queue_element = encoder_queue.get();
    GstElement* encoder_element = encoder.get();
    GstElement* parser_element = parser.get();
    GstElement* decoder_queue_element = decoder_queue.get();
    GstElement* decoder_element = decoder.get();
    GstElement* display_converter_element = display_converter.get();
    GstElement* encoded_tee_element = encoded_tee.get();
    GstElement* web_queue_element = web_queue.get();
    GstElement* web_valve_element = web_valve.get();
    GstElement* h264_payloader_element = h264_payloader.get();
    GstElement* webrtc_element = webrtc.get();
    GstElement* tee_element = tee.get();
    GstElement* raw_queue_element = raw_queue.get();
    GstElement* valve_element = valve.get();
    GstElement* effect_queue_element = effect_queue.get();
    GstElement* effect_converter_element = effect_converter.get();
    GstElement* selector_element = selector.get();
    elements.flip = flip.get();
    elements.inverter = inverter.get();
    elements.inversion_selector = selector.get();
    elements.inversion_valve = valve.get();
    elements.scale_caps_filter = scale_caps_filter.get();
    elements.viewport_compositor = viewport_compositor.get();
    if ((flip && !add_element(bin, flip))
        || (inversion_input_converter
            && !add_element(bin, inversion_input_converter))
        || (rgba_caps_filter && !add_element(bin, rgba_caps_filter))
        || (tee && !add_element(bin, tee))
        || (raw_queue && !add_element(bin, raw_queue))
        || (valve && !add_element(bin, valve))
        || (effect_queue && !add_element(bin, effect_queue))
        || (inverter && !add_element(bin, inverter))
        || (effect_converter && !add_element(bin, effect_converter))
        || (selector && !add_element(bin, selector))
        || !add_element(bin, scale_caps_filter)
        || (viewport_compositor && !add_element(bin, viewport_compositor))
        || !add_element(bin, encoder_input_converter)
        || (web_encoder_caps_filter
            && !add_element(bin, web_encoder_caps_filter))
        || !add_element(bin, encoder_queue)
        || !add_element(bin, encoder)
        || !add_element(bin, parser)
        || (decoder_queue && !add_element(bin, decoder_queue))
        || (decoder && !add_element(bin, decoder))
        || (display_converter && !add_element(bin, display_converter))
        || (encoded_tee && !add_element(bin, encoded_tee))
        || (web_queue && !add_element(bin, web_queue))
        || (web_valve && !add_element(bin, web_valve))
        || (h264_payloader && !add_element(bin, h264_payloader))
        || (webrtc && !add_element(bin, webrtc))) {
        error = "GStreamer could not add a video processing element to the "
            "preview pipeline.";
        return false;
    }

    GstElement* tail = input;
    const auto link_next = [&tail, &error](GstElement* next, const char* name) {
        if (!gst_element_link(tail, next)) {
            error = "GStreamer could not link the preview to " + std::string(name)
                + ".";
            return false;
        }
        tail = next;
        return true;
    };

    if (interactive_inversion) {
        if (!link_next(
                inversion_input_converter_element,
                "the inversion input videoconvert")
            || !link_next(
                rgba_caps_filter_element,
                "the inversion RGBA capsfilter")
            || !link_next(tee_element, "the inversion tee")
            || !gst_element_link(tee_element, raw_queue_element)
            || !gst_element_link(raw_queue_element, selector_element)
            || !gst_element_link(tee_element, valve_element)
            || !gst_element_link(valve_element, effect_queue_element)
            || !gst_element_link(effect_queue_element, elements.inverter)
            || !gst_element_link(elements.inverter, effect_converter_element)
            || !gst_element_link(effect_converter_element, selector_element)) {
            error = "GStreamer could not link the interactive inversion branches.";
            return false;
        }

        elements.inversion_selector = selector_element;
        elements.inversion_valve = valve_element;
        std::string selection_error;
        if (!select_inversion_branch(
                elements,
                transforms.invert,
                false,
                selection_error)) {
            error = selection_error;
            return false;
        }
        tail = selector_element;
    } else if (elements.inverter != nullptr) {
        if (!link_next(
                rgba_caps_filter_element,
                "the inversion RGBA capsfilter")
            || !link_next(elements.inverter, "frei0r-filter-invert0r")) {
            return false;
        }
    }
    if (elements.viewport_compositor != nullptr) {
        GstPad* compositor_sink_pad = nullptr;
#if GST_CHECK_VERSION(1, 20, 0)
        compositor_sink_pad = gst_element_request_pad_simple(
            elements.viewport_compositor, "sink_%u");
#else
        compositor_sink_pad = gst_element_get_request_pad(
            elements.viewport_compositor, "sink_%u");
#endif
        GstPad* input_src_pad = gst_element_get_static_pad(tail, "src");
        if (compositor_sink_pad == nullptr || input_src_pad == nullptr) {
            if (compositor_sink_pad != nullptr) {
                gst_element_release_request_pad(
                    elements.viewport_compositor,
                    compositor_sink_pad);
                gst_object_unref(compositor_sink_pad);
            }
            if (input_src_pad != nullptr) {
                gst_object_unref(input_src_pad);
            }
            error = "GStreamer could not create the centered viewport input.";
            return false;
        }
        const GstPadLinkReturn link_result =
            gst_pad_link(input_src_pad, compositor_sink_pad);
        gst_object_unref(input_src_pad);
        if (link_result != GST_PAD_LINK_OK) {
            gst_element_release_request_pad(
                elements.viewport_compositor,
                compositor_sink_pad);
            gst_object_unref(compositor_sink_pad);
            error = "GStreamer could not link the centered output viewport.";
            return false;
        }
        elements.viewport_sink_pad = compositor_sink_pad;
        gst_object_unref(compositor_sink_pad);
        tail = elements.viewport_compositor;
    }

    if (elements.flip != nullptr && !link_next(elements.flip, "videoflip")) {
        return false;
    }
    if (!link_next(elements.scale_caps_filter, "the output viewport capsfilter")
        || !link_next(
            encoder_input_converter_element,
            "the encoder input videoconvert")) {
        return false;
    }
    if (web_encoder_caps_filter_element
        && !link_next(
            web_encoder_caps_filter_element,
            "the WebRTC I420 encoder format")) {
        return false;
    }
    if (!link_next(encoder_queue_element, "the encoder-stage queue")
        || !link_next(encoder_element, "the H.264 encoder")
        || !link_next(parser_element, "the H.264 parser")) {
        return false;
    }
    if (web_stream != nullptr) {
        if (output != nullptr) {
            if (!link_next(encoded_tee_element, "the H.264 output tee")
                || !gst_element_link(
                    encoded_tee_element,
                    decoder_queue_element)
                || !gst_element_link(encoded_tee_element, web_queue_element)) {
                error = "GStreamer could not link the H.264 output branches.";
                return false;
            }
            tail = decoder_queue_element;
        } else if (!link_next(web_queue_element, "the WebRTC output queue")) {
            return false;
        }
        if (!gst_element_link(web_queue_element, web_valve_element)
            || !gst_element_link(web_valve_element, h264_payloader_element)
            || !gst_element_link(h264_payloader_element, webrtc_element)) {
            error = "GStreamer could not link the WebRTC H.264 output branch.";
            return false;
        }
        if (output == nullptr) {
            return true;
        }
    } else if (!link_next(decoder_queue_element, "the decoder-stage queue")) {
        return false;
    }
    if (!link_next(decoder_element, "the H.264 decoder")
        || !link_next(display_converter_element, "the display videoconvert")
        || !link_next(output, "the video sink")) {
        return false;
    }

    return true;
}

bool wcam_app::toggle_horizontal_flip(
    PreviewProcessingElements& elements,
    std::string& status)
{
    elements.flip_horizontally = !elements.flip_horizontally;
    if (!set_flip_method(elements, status)) {
        elements.flip_horizontally = !elements.flip_horizontally;
        return false;
    }
    return true;
}

bool wcam_app::toggle_vertical_flip(
    PreviewProcessingElements& elements,
    std::string& status)
{
    elements.flip_vertically = !elements.flip_vertically;
    if (!set_flip_method(elements, status)) {
        elements.flip_vertically = !elements.flip_vertically;
        return false;
    }
    return true;
}

bool wcam_app::toggle_color_inversion(
    PreviewProcessingElements& elements,
    std::string& status)
{
    if (elements.inverter == nullptr
        || elements.inversion_selector == nullptr
        || elements.inversion_valve == nullptr) {
        status = "Color inversion is unavailable: install "
            "'gstreamer1.0-plugins-bad' and 'frei0r-plugins' "
            "(run 'make setup') and enable interactive controls.";
        return false;
    }

    const bool next_state = !elements.invert;
    std::string error;
    if (!select_inversion_branch(elements, next_state, true, error)) {
        status = error;
        return false;
    }
    elements.invert = next_state;
    status = elements.invert
        ? "Color inversion enabled."
        : "Color inversion disabled.";
    return true;
}

bool wcam_app::adjust_output_scale(
    PreviewProcessingElements& elements,
    int direction,
    std::string& status,
    std::string& error)
{
    error.clear();
    if (elements.scale_caps_filter == nullptr
        || elements.viewport_compositor == nullptr
        || elements.viewport_sink_pad == nullptr
        || (direction != -1 && direction != 1)) {
        error = "Invalid output scaling controls.";
        return false;
    }

    if (elements.input_width == 0 || elements.input_height == 0) {
        GstCaps* input_caps =
            gst_pad_get_current_caps(elements.viewport_sink_pad);
        if (input_caps == nullptr || gst_caps_get_size(input_caps) == 0) {
            if (input_caps != nullptr) {
                gst_caps_unref(input_caps);
            }
            error = "The video dimensions are not negotiated yet; try again "
                "in a moment.";
            return false;
        }

        const GstStructure* structure = gst_caps_get_structure(input_caps, 0);
        const gboolean has_dimensions = structure != nullptr
            && gst_structure_get_int(
                structure,
                "width",
                &elements.input_width)
            && gst_structure_get_int(
                structure,
                "height",
                &elements.input_height);
        gst_caps_unref(input_caps);
        if (!has_dimensions
            || elements.input_width <= 0
            || elements.input_height <= 0) {
            error = "GStreamer negotiated video caps without valid dimensions.";
            return false;
        }
    }

    constexpr double scale_step = 1.1;
    constexpr double minimum_scale = 0.25;
    constexpr double maximum_scale = 4.0;
    const double requested_scale = direction > 0
        ? elements.scale_factor * scale_step
        : elements.scale_factor / scale_step;
    const double next_scale =
        std::clamp(requested_scale, minimum_scale, maximum_scale);
    if (next_scale == elements.scale_factor) {
        status = next_scale == maximum_scale
            ? "Maximum output scale reached (400%)."
            : "Minimum output scale reached (25%).";
        return true;
    }

    const double width = elements.input_width * next_scale;
    const double height = elements.input_height * next_scale;
    if (!std::isfinite(width) || !std::isfinite(height)
        || width > G_MAXINT - 2 || height > G_MAXINT - 2) {
        error = "The requested output dimensions exceed GStreamer limits.";
        return false;
    }
    const int output_width = even_dimension(width);
    const int output_height = even_dimension(height);
    const int xpos = static_cast<int>(std::floor(
        (elements.input_width - output_width) / 2.0));
    const int ypos = static_cast<int>(std::floor(
        (elements.input_height - output_height) / 2.0));

    GstCaps* viewport_caps = nullptr;
    if (!elements.viewport_enabled) {
        viewport_caps = gst_caps_new_simple(
            "video/x-raw",
            "width",
            G_TYPE_INT,
            elements.input_width,
            "height",
            G_TYPE_INT,
            elements.input_height,
            nullptr);
        if (viewport_caps == nullptr) {
            error = "GStreamer could not create fixed output viewport caps.";
            return false;
        }
    }

    if (viewport_caps != nullptr) {
        g_object_set(elements.scale_caps_filter, "caps", viewport_caps, nullptr);
        gst_caps_unref(viewport_caps);
    }
    g_object_set(
        elements.viewport_sink_pad,
        "xpos",
        xpos,
        "ypos",
        ypos,
        "width",
        output_width,
        "height",
        output_height,
        nullptr);
    elements.viewport_enabled = true;

    elements.scale_factor = next_scale;
    status = "Scaled image: " + std::to_string(output_width) + "x"
        + std::to_string(output_height) + " centered in "
        + std::to_string(elements.input_width) + "x"
        + std::to_string(elements.input_height) + " preview ("
        + std::to_string(static_cast<int>(std::lround(next_scale * 100.0)))
        + "%; aspect ratio preserved to the nearest even pixel dimensions).";
    return true;
}
