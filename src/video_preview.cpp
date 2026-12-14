#include "wcam_app/video_preview.hpp"
#include "wcam_app/frame_rate.hpp"
#include "wcam_app/web_stream.hpp"

#include <gst/gst.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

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

class TerminalInput
{
public:
    TerminalInput() = default;

    ~TerminalInput()
    {
        if (configured_) {
            tcsetattr(STDIN_FILENO, TCSANOW, &original_);
        }
    }

    bool configure(std::string& error)
    {
        if (!isatty(STDIN_FILENO)) {
            return true;
        }

        if (tcgetattr(STDIN_FILENO, &original_) != 0) {
            error = "Could not read terminal settings: "
                + std::string(std::strerror(errno)) + ".";
            return false;
        }

        termios interactive = original_;
        interactive.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        interactive.c_cc[VMIN] = 0;
        interactive.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &interactive) != 0) {
            error = "Could not enable interactive terminal controls: "
                + std::string(std::strerror(errno)) + ".";
            return false;
        }
        configured_ = true;
        return true;
    }

    bool enabled() const
    {
        return configured_;
    }

    bool read_available(char* buffer, std::size_t capacity, ssize_t& count,
        std::string& error) const
    {
        count = 0;
        if (!configured_) {
            return true;
        }

        pollfd input{STDIN_FILENO, POLLIN, 0};
        const int result = poll(&input, 1, 0);
        if (result < 0) {
            if (errno == EINTR) {
                return true;
            }
            error = "Could not poll terminal input: "
                + std::string(std::strerror(errno)) + ".";
            return false;
        }
        if (result == 0 || (input.revents & POLLIN) == 0) {
            return true;
        }

        count = read(STDIN_FILENO, buffer, capacity);
        if (count < 0 && errno != EAGAIN && errno != EINTR) {
            error = "Could not read terminal input: "
                + std::string(std::strerror(errno)) + ".";
            return false;
        }
        if (count < 0) {
            count = 0;
        }
        return true;
    }

private:
    termios original_{};
    bool configured_ = false;
};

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

GstPadProbeReturn count_video_buffer(
    GstPad*,
    GstPadProbeInfo* info,
    gpointer counter_data)
{
    if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) != 0) {
        static_cast<wcam_app::FrameRateCounter*>(counter_data)->record_frame();
    }
    return GST_PAD_PROBE_OK;
}

bool add_frame_rate_probe(
    GstElement* element,
    const char* pad_name,
    wcam_app::FrameRateCounter& counter,
    const char* description,
    std::string& error)
{
    GstPad* pad = gst_element_get_static_pad(element, pad_name);
    if (pad == nullptr) {
        error = "Could not find the " + std::string(description)
            + " pad for FPS measurement.";
        return false;
    }

    const gulong probe_id = gst_pad_add_probe(
        pad,
        GST_PAD_PROBE_TYPE_BUFFER,
        count_video_buffer,
        &counter,
        nullptr);
    gst_object_unref(pad);
    if (probe_id == 0) {
        error = "Could not monitor the " + std::string(description)
            + " frame rate.";
        return false;
    }
    return true;
}

std::string format_local_frame_rates(double input_fps, double sink_fps)
{
    std::ostringstream text;
    text << std::fixed << std::setprecision(1)
         << "Camera input: " << input_fps << " FPS\n"
         << "Display sink: " << sink_fps << " FPS";
    return text.str();
}

void print_frame_rate_report(
    const char* label,
    std::uint64_t input_frames,
    std::uint64_t sink_frames,
    double elapsed_seconds,
    bool web_stream_enabled)
{
    const auto input_average = wcam_app::average_frame_rate(input_frames, elapsed_seconds);
    const auto summary = web_stream_enabled
        ? std::nullopt
        : wcam_app::summarize_frame_rates(input_frames, sink_frames, elapsed_seconds);
    if (!input_average || (!web_stream_enabled && !summary)) {
        g_printerr("%s: unavailable (no input or display buffers observed, "
            "or invalid measurement duration).\n", label);
        return;
    }

    std::ostringstream report;
    report << std::fixed << std::setprecision(2)
           << label << ": duration=" << elapsed_seconds << "s, input="
           << *input_average << " FPS (" << input_frames << " buffers)";
    if (summary) {
        report << ", sink=" << summary->sink_fps << " FPS ("
               << sink_frames << " buffers), difference(sink-input)="
               << std::showpos << summary->difference_fps << " FPS";
    } else {
        report << ", browser output FPS unavailable to the app";
    }
    g_print("%s\n", report.str().c_str());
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

bool handle_terminal_input(
    TerminalInput& terminal,
    wcam_app::PreviewProcessingElements& processing,
    wcam_app::WebStreamServer* web_server,
    std::string& error)
{
    char input[32];
    ssize_t count = 0;
    if (!terminal.read_available(input, sizeof(input), count, error)) {
        return false;
    }

    for (ssize_t index = 0; index < count; ++index) {
        std::string status;
        switch (input[index]) {
        case '+':
        case '=':
            if (wcam_app::adjust_output_scale(processing, 1, status, error)) {
                g_print("%s\n", status.c_str());
                if (web_server != nullptr) {
                    web_server->publish_controls(status);
                }
            } else {
                g_printerr("%s\n", error.c_str());
                error.clear();
            }
            break;
        case '-':
        case '_':
            if (wcam_app::adjust_output_scale(processing, -1, status, error)) {
                g_print("%s\n", status.c_str());
                if (web_server != nullptr) {
                    web_server->publish_controls(status);
                }
            } else {
                g_printerr("%s\n", error.c_str());
                error.clear();
            }
            break;
        case 'h':
        case 'H':
            if (!wcam_app::toggle_horizontal_flip(processing, status)) {
                g_printerr("%s\n", status.c_str());
            } else {
                g_print("%s\n", status.c_str());
                if (web_server != nullptr) {
                    web_server->publish_controls(status);
                }
            }
            break;
        case 'v':
        case 'V':
            if (!wcam_app::toggle_vertical_flip(processing, status)) {
                g_printerr("%s\n", status.c_str());
            } else {
                g_print("%s\n", status.c_str());
                if (web_server != nullptr) {
                    web_server->publish_controls(status);
                }
            }
            break;
        case 'i':
        case 'I':
            if (!wcam_app::toggle_color_inversion(processing, status)) {
                g_printerr("%s\n", status.c_str());
            } else {
                g_print("%s\n", status.c_str());
                if (web_server != nullptr) {
                    web_server->publish_controls(status);
                }
            }
            break;
        case 'q':
        case 'Q':
            stop_requested = 1;
            g_print("Stopping preview.\n");
            break;
        case '?':
            g_print("Preview controls: +/- zoom around center, h horizontal flip, "
                "v vertical flip, i invert colors, q quit, Ctrl+C stop.\n");
            break;
        default:
            break;
        }
    }
    return true;
}

}

bool wcam_app::run_video_preview(
    CameraSourceElement source,
    CameraSourceCaps resolution_caps,
    const PreviewTransforms& transforms,
    bool web_stream_enabled,
    std::string& error)
{
    error.clear();
    if (!source) {
        error = "No camera source element was provided.";
        return false;
    }

    FrameRateCounter input_fps_counter;
    FrameRateCounter sink_fps_counter;
    PipelineHandle pipeline(gst_pipeline_new("wcam-preview"));
    if (!pipeline) {
        error = "GStreamer could not create the preview pipeline.";
        return false;
    }

    const bool resolution_requested = static_cast<bool>(resolution_caps);
    const bool interactive_controls =
        isatty(STDIN_FILENO) != 0 || web_stream_enabled;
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
    const char* sink_factory = nullptr;
    ElementHandle sink;
    if (!web_stream_enabled) {
        sink_factory = select_video_sink_factory();
        sink.reset(gst_element_factory_make(sink_factory, "preview-sink"));
        if (!sink && std::string(sink_factory) != "autovideosink") {
            sink_factory = "autovideosink";
            sink.reset(gst_element_factory_make(sink_factory, "preview-sink"));
        }
        if (!sink) {
            error = "GStreamer could not create the '"
                + std::string(sink_factory) + "' element.";
            return false;
        }
        g_print("Using GStreamer video sink: %s\n", sink_factory);
    }

    GstElement* source_element = source.get();
    GstElement* caps_filter_element = caps_filter.get();
    GstElement* decoder_element = decoder.get();
    GstElement* converter_element = converter.get();
    GstElement* sink_element = sink.get();
    GstBin* bin = GST_BIN(pipeline.get());
    if (!add_element(bin, source)
        || (caps_filter && !add_element(bin, caps_filter))
        || (decoder && !add_element(bin, decoder))
        || !add_element(bin, converter)
        || (sink && !add_element(bin, sink))) {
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
    PreviewProcessingElements processing;
    WebRtcStreamElements web_stream_elements;
    if (!append_preview_processing_chain(
            bin,
            converter_element,
            sink_element,
            transforms,
            interactive_controls,
            processing,
            error,
            web_stream_enabled ? &web_stream_elements : nullptr,
            !web_stream_enabled)) {
        return false;
    }

    if (!add_frame_rate_probe(
            converter_element,
            "src",
            input_fps_counter,
            "camera input",
            error)) {
        return false;
    }
    if (!web_stream_enabled
        && !add_frame_rate_probe(
            sink_element,
            "sink",
            sink_fps_counter,
            "display output",
            error)) {
        return false;
    }

    std::unique_ptr<WebStreamServer> web_server;
    if (web_stream_enabled) {
        web_server = std::make_unique<WebStreamServer>(
            bin,
            web_stream_elements.webrtc,
            web_stream_elements.valve,
            web_stream_elements.payloader,
            processing);
        if (!web_server->start(error)) {
            return false;
        }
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

    TerminalInput terminal;
    if (!terminal.configure(error)) {
        return false;
    }
    if (terminal.enabled()) {
        g_print("Interactive controls: +/- zoom around center, h horizontal flip, "
            "v vertical flip, i invert colors, q quit, Ctrl+C stop. "
            "Press ? for help.\n");
    }

    const auto sampling_start = FrameRateCounter::Clock::now();
    input_fps_counter.start_sampling(sampling_start);
    if (!web_stream_enabled) {
        sink_fps_counter.start_sampling(sampling_start);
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

    auto interval_start = sampling_start;
    std::uint64_t interval_input_start = 0;
    std::uint64_t interval_sink_start = 0;
    bool preview_succeeded = true;
    while (!stop_requested) {
        if (!handle_terminal_input(
                terminal,
                processing,
                web_server.get(),
                error)) {
            preview_succeeded = false;
            break;
        }
        if (stop_requested) {
            break;
        }
        MessageHandle message(gst_bus_timed_pop_filtered(
            bus.get(),
            100 * GST_MSECOND,
            static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS)));
        if (web_server) {
            web_server->dispatch();
        }
        const auto sample_time = FrameRateCounter::Clock::now();
        const bool input_rate_updated =
            input_fps_counter.sample(sample_time);
        const bool sink_rate_updated = !web_stream_enabled
            && sink_fps_counter.sample(sample_time);
        if (input_rate_updated && web_server) {
            web_server->publish_input_fps(
                input_fps_counter.frames_per_second());
        }
        if (processing.frame_rate_overlay != nullptr
            && (input_rate_updated || sink_rate_updated)) {
            const std::string text = format_local_frame_rates(
                input_fps_counter.frames_per_second(),
                sink_fps_counter.frames_per_second());
            g_object_set(
                processing.frame_rate_overlay,
                "text",
                text.c_str(),
                nullptr);
        }
        if (sample_time - interval_start >= std::chrono::seconds(10)) {
            const auto input_frames = input_fps_counter.frame_count();
            const auto sink_frames = sink_fps_counter.frame_count();
            print_frame_rate_report(
                "FPS interval",
                input_frames - interval_input_start,
                sink_frames - interval_sink_start,
                std::chrono::duration<double>(sample_time - interval_start).count(),
                web_stream_enabled);
            interval_start = sample_time;
            interval_input_start = input_frames;
            interval_sink_start = sink_frames;
        }
        if (!message) {
            continue;
        }

        if (GST_MESSAGE_TYPE(message.get()) == GST_MESSAGE_ERROR) {
            error = describe_gstreamer_error(message.get());
            preview_succeeded = false;
            break;
        }
        if (GST_MESSAGE_TYPE(message.get()) == GST_MESSAGE_EOS) {
            break;
        }
    }

    const auto measurement_end = FrameRateCounter::Clock::now();
    const auto input_frames = input_fps_counter.frame_count();
    const auto sink_frames = sink_fps_counter.frame_count();
    const double elapsed_seconds =
        std::chrono::duration<double>(measurement_end - sampling_start).count();
    if (interval_start != sampling_start) {
        print_frame_rate_report(
            "FPS final interval",
            input_frames - interval_input_start,
            sink_frames - interval_sink_start,
            std::chrono::duration<double>(measurement_end - interval_start).count(),
            web_stream_enabled);
    }
    print_frame_rate_report(
        "FPS summary", input_frames, sink_frames, elapsed_seconds, web_stream_enabled);

    return preview_succeeded;
}
