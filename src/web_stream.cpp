#include "wcam_app/web_stream.hpp"

#define GST_USE_UNSTABLE_API

#include <gio/gio.h>
#include <gst/sdp/gstsdpmessage.h>
#include <gst/webrtc/webrtc.h>
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>

#include <cstring>
#include <string>

namespace {

constexpr guint first_web_port = 8080;
constexpr guint last_web_port = 65535;

struct PendingIceMessage {
    SoupWebsocketConnection* connection;
    guint mline_index;
    std::string candidate;
};

#ifdef WCAM_USE_LIBSOUP3
using SoupResponseMessage = SoupServerMessage;
#else
using SoupResponseMessage = SoupMessage;
#endif

void send_json(
    SoupWebsocketConnection* connection,
    const char* type,
    const char* field,
    const char* value,
    gint mline_index = -1)
{
    if (connection == nullptr
        || soup_websocket_connection_get_state(connection)
            != SOUP_WEBSOCKET_STATE_OPEN) {
        return;
    }

    JsonBuilder* builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "type");
    json_builder_add_string_value(builder, type);
    if (field != nullptr && value != nullptr) {
        json_builder_set_member_name(builder, field);
        json_builder_add_string_value(builder, value);
    }
    if (mline_index >= 0) {
        json_builder_set_member_name(builder, "sdpMLineIndex");
        json_builder_add_int_value(builder, mline_index);
    }
    json_builder_end_object(builder);

    JsonGenerator* generator = json_generator_new();
    JsonNode* root = json_builder_get_root(builder);
    json_generator_set_root(generator, root);
    gchar* text = json_generator_to_data(generator, nullptr);
    soup_websocket_connection_send_text(connection, text);

    g_free(text);
    json_node_free(root);
    g_object_unref(generator);
    g_object_unref(builder);
}

void send_control_state(
    SoupWebsocketConnection* connection,
    const wcam_app::PreviewProcessingElements& processing,
    const char* status)
{
    if (connection == nullptr
        || soup_websocket_connection_get_state(connection)
            != SOUP_WEBSOCKET_STATE_OPEN) {
        return;
    }

    JsonBuilder* builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "type");
    json_builder_add_string_value(builder, "controls");
    json_builder_set_member_name(builder, "status");
    json_builder_add_string_value(builder, status);
    json_builder_set_member_name(builder, "flipHorizontal");
    json_builder_add_boolean_value(builder, processing.flip_horizontally);
    json_builder_set_member_name(builder, "flipVertical");
    json_builder_add_boolean_value(builder, processing.flip_vertically);
    json_builder_set_member_name(builder, "invert");
    json_builder_add_boolean_value(builder, processing.invert);
    json_builder_set_member_name(builder, "scalePercent");
    json_builder_add_int_value(
        builder,
        static_cast<gint>(processing.scale_factor * 100.0 + 0.5));
    json_builder_set_member_name(builder, "canFlip");
    json_builder_add_boolean_value(builder, processing.flip_available);
    json_builder_set_member_name(builder, "canInvert");
    json_builder_add_boolean_value(builder, processing.inversion_available);
    json_builder_set_member_name(builder, "canScale");
    json_builder_add_boolean_value(
        builder,
        processing.viewport_compositor != nullptr);
    json_builder_end_object(builder);

    JsonGenerator* generator = json_generator_new();
    JsonNode* root = json_builder_get_root(builder);
    json_generator_set_root(generator, root);
    gchar* text = json_generator_to_data(generator, nullptr);
    soup_websocket_connection_send_text(connection, text);

    g_free(text);
    json_node_free(root);
    g_object_unref(generator);
    g_object_unref(builder);
}

void send_input_frame_rate(
    SoupWebsocketConnection* connection,
    double frames_per_second)
{
    if (connection == nullptr
        || soup_websocket_connection_get_state(connection)
            != SOUP_WEBSOCKET_STATE_OPEN) {
        return;
    }

    JsonBuilder* builder = json_builder_new();
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "type");
    json_builder_add_string_value(builder, "fps");
    json_builder_set_member_name(builder, "inputFps");
    json_builder_add_double_value(builder, frames_per_second);
    json_builder_end_object(builder);

    JsonGenerator* generator = json_generator_new();
    JsonNode* root = json_builder_get_root(builder);
    json_generator_set_root(generator, root);
    gchar* text = json_generator_to_data(generator, nullptr);
    soup_websocket_connection_send_text(connection, text);

    g_free(text);
    json_node_free(root);
    g_object_unref(generator);
    g_object_unref(builder);
}

bool wait_for_promise(GstPromise* promise, std::string& error)
{
    const GstPromiseResult result = gst_promise_wait(promise);
    gst_promise_unref(promise);
    if (result != GST_PROMISE_RESULT_REPLIED) {
        error = "GStreamer did not complete the WebRTC negotiation request.";
        return false;
    }
    return true;
}

bool set_description(
    GstElement* webrtc,
    const char* action,
    GstWebRTCSessionDescription* description,
    std::string& error)
{
    GstPromise* promise = gst_promise_new();
    g_signal_emit_by_name(webrtc, action, description, promise);
    return wait_for_promise(promise, error);
}

bool select_h264_payload_type(
    const GstSDPMessage* sdp,
    guint& payload_type,
    std::string& error)
{
    for (guint media_index = 0;
         media_index < gst_sdp_message_medias_len(sdp);
         ++media_index) {
        const GstSDPMedia* media =
            gst_sdp_message_get_media(sdp, media_index);
        if (media == nullptr
            || g_strcmp0(gst_sdp_media_get_media(media), "video") != 0) {
            continue;
        }

        for (guint format_index = 0;
             format_index < gst_sdp_media_formats_len(media);
             ++format_index) {
            const gchar* format =
                gst_sdp_media_get_format(media, format_index);
            if (format == nullptr) {
                continue;
            }
            gchar* end = nullptr;
            const guint64 parsed_payload =
                g_ascii_strtoull(format, &end, 10);
            if (end == format || *end != '\0' || parsed_payload > 127) {
                continue;
            }

            const std::string prefix = std::string(format) + " ";
            bool is_h264 = false;
            bool packetization_mode_one = false;
            for (guint attribute_index = 0;
                 attribute_index < gst_sdp_media_attributes_len(media);
                 ++attribute_index) {
                const GstSDPAttribute* attribute =
                    gst_sdp_media_get_attribute(media, attribute_index);
                if (attribute == nullptr || attribute->value == nullptr
                    || !g_str_has_prefix(attribute->value, prefix.c_str())) {
                    continue;
                }

                const gchar* value = attribute->value + prefix.size();
                if (g_str_equal(attribute->key, "rtpmap")) {
                    is_h264 = g_ascii_strncasecmp(value, "H264/90000", 10) == 0
                        && (value[10] == '\0' || value[10] == ' ');
                } else if (g_str_equal(attribute->key, "fmtp")) {
                    packetization_mode_one =
                        g_strstr_len(value, -1, "packetization-mode=1") != nullptr;
                }
            }
            if (is_h264 && packetization_mode_one) {
                payload_type = static_cast<guint>(parsed_payload);
                return true;
            }
        }
    }

    error = "The browser offer has no H.264 RTP codec using packetization mode 1.";
    return false;
}

}

struct wcam_app::WebStreamServer::Impl {
    GstBin* pipeline;
    GstElement* webrtc;
    GstElement* valve;
    GstElement* payloader;
    PreviewProcessingElements& processing;
    SoupServer* server = nullptr;
    SoupWebsocketConnection* connection = nullptr;
    gulong ice_handler = 0;
    gulong state_handler = 0;
    gchar* web_page = nullptr;
    gsize web_page_size = 0;

    Impl(
        GstBin* pipeline_bin,
        GstElement* webrtc_element,
        GstElement* stream_valve,
        GstElement* stream_payloader,
        PreviewProcessingElements& preview_processing)
        : pipeline(pipeline_bin != nullptr
              ? GST_BIN(gst_object_ref(pipeline_bin))
              : nullptr),
          webrtc(webrtc_element != nullptr
              ? GST_ELEMENT(gst_object_ref(webrtc_element))
              : nullptr),
          valve(stream_valve != nullptr
              ? GST_ELEMENT(gst_object_ref(stream_valve))
              : nullptr),
          payloader(stream_payloader != nullptr
              ? GST_ELEMENT(gst_object_ref(stream_payloader))
              : nullptr),
          processing(preview_processing)
    {
    }

    ~Impl()
    {
        if (valve != nullptr) {
            g_object_set(valve, "drop", TRUE, nullptr);
        }
        if (webrtc != nullptr) {
            gst_element_set_state(webrtc, GST_STATE_NULL);
            if (ice_handler != 0) {
                g_signal_handler_disconnect(webrtc, ice_handler);
            }
            if (state_handler != 0) {
                g_signal_handler_disconnect(webrtc, state_handler);
            }
        }
        if (connection != nullptr) {
            g_signal_handlers_disconnect_by_data(connection, this);
            soup_websocket_connection_close(
                connection,
                SOUP_WEBSOCKET_CLOSE_NORMAL,
                nullptr);
            g_object_unref(connection);
        }
        if (server != nullptr) {
            soup_server_disconnect(server);
            g_object_unref(server);
        }
        if (webrtc != nullptr) {
            gst_object_unref(webrtc);
        }
        if (valve != nullptr) {
            gst_object_unref(valve);
        }
        if (payloader != nullptr) {
            gst_object_unref(payloader);
        }
        if (pipeline != nullptr) {
            gst_object_unref(pipeline);
        }
        g_free(web_page);
    }

    static void handle_page_response(
        gpointer user_data,
        const char* path,
        SoupMemoryUse memory_use,
        SoupResponseMessage* message)
    {
        auto* self = static_cast<Impl*>(user_data);
        if (g_strcmp0(path, "/") != 0
            && g_strcmp0(path, "/index.html") != 0) {
#ifdef WCAM_USE_LIBSOUP3
            soup_server_message_set_status(message, SOUP_STATUS_NOT_FOUND, nullptr);
#else
            soup_message_set_status(message, SOUP_STATUS_NOT_FOUND);
#endif
            return;
        }
#ifdef WCAM_USE_LIBSOUP3
        soup_server_message_set_status(message, SOUP_STATUS_OK, nullptr);
        soup_server_message_set_response(
            message,
            "text/html; charset=utf-8",
            memory_use,
            self->web_page,
            self->web_page_size);
#else
        soup_message_set_status(message, SOUP_STATUS_OK);
        soup_message_set_response(
            message,
            "text/html; charset=utf-8",
            memory_use,
            self->web_page,
            self->web_page_size);
#endif
    }

#ifdef WCAM_USE_LIBSOUP3
    static void handle_page(
        SoupServer*,
        SoupServerMessage* message,
        const char* path,
        GHashTable*,
        gpointer user_data)
    {
        handle_page_response(user_data, path, SOUP_MEMORY_COPY, message);
    }

    static void handle_websocket(
        SoupServer*,
        SoupServerMessage*,
        const char*,
        SoupWebsocketConnection* connection,
        gpointer user_data)
    {
        accept_websocket(connection, user_data);
    }
#else
    static void handle_page(
        SoupServer*,
        SoupMessage* message,
        const char* path,
        GHashTable*,
        SoupClientContext*,
        gpointer user_data)
    {
        handle_page_response(user_data, path, SOUP_MEMORY_COPY, message);
    }

    static void handle_websocket(
        SoupServer*,
        SoupWebsocketConnection* connection,
        const char*,
        SoupClientContext*,
        gpointer user_data)
    {
        accept_websocket(connection, user_data);
    }
#endif

    static void accept_websocket(
        SoupWebsocketConnection* connection,
        gpointer user_data)
    {
        auto* self = static_cast<Impl*>(user_data);
        if (self->webrtc == nullptr) {
            soup_websocket_connection_close(
                connection,
                SOUP_WEBSOCKET_CLOSE_GOING_AWAY,
                "The WebRTC pipeline could not be restarted.");
            return;
        }
        if (self->connection != nullptr) {
            soup_websocket_connection_close(
                connection,
                SOUP_WEBSOCKET_CLOSE_POLICY_VIOLATION,
                "Only one browser viewer is supported.");
            return;
        }

        self->connection = SOUP_WEBSOCKET_CONNECTION(
            g_object_ref(connection));
        g_signal_connect(
            connection,
            "message",
            G_CALLBACK(handle_message),
            self);
        g_signal_connect(
            connection,
            "closed",
            G_CALLBACK(handle_closed),
            self);
        g_object_set(self->valve, "drop", TRUE, nullptr);
        if (!gst_element_sync_state_with_parent(self->webrtc)) {
            send_json(
                connection,
                "error",
                "message",
                "Could not start the WebRTC pipeline branch.");
            soup_websocket_connection_close(
                connection,
                SOUP_WEBSOCKET_CLOSE_GOING_AWAY,
                "Could not start the WebRTC pipeline branch.");
            return;
        }
        g_print("WebRTC browser connected to signaling.\n");
        self->publish_controls("Signaling connected; waiting for media.");
    }

    static void handle_message(
        SoupWebsocketConnection* connection,
        SoupWebsocketDataType data_type,
        GBytes* data,
        gpointer user_data)
    {
        auto* self = static_cast<Impl*>(user_data);
        if (connection != self->connection
            || data_type != SOUP_WEBSOCKET_DATA_TEXT) {
            return;
        }

        gsize size = 0;
        const auto* text = static_cast<const gchar*>(
            g_bytes_get_data(data, &size));
        JsonParser* parser = json_parser_new();
        GError* parse_error = nullptr;
        if (!json_parser_load_from_data(
                parser,
                text,
                static_cast<gssize>(size),
                &parse_error)) {
            send_json(
                connection,
                "error",
                "message",
                parse_error != nullptr
                    ? parse_error->message
                    : "Invalid signaling message.");
            g_clear_error(&parse_error);
            g_object_unref(parser);
            return;
        }

        JsonNode* root = json_parser_get_root(parser);
        JsonObject* object = root != nullptr
                && JSON_NODE_HOLDS_OBJECT(root)
            ? json_node_get_object(root)
            : nullptr;
        const gchar* type = get_string_member(object, "type");
        bool succeeded = false;
        std::string error;
        if (type != nullptr && g_str_equal(type, "offer")) {
            const gchar* sdp = get_string_member(object, "sdp");
            succeeded = sdp != nullptr && self->process_offer(sdp, error);
            if (sdp == nullptr) {
                error = "The WebRTC offer did not include an SDP description.";
            }
        } else if (type != nullptr && g_str_equal(type, "ice")) {
            succeeded = self->process_ice(object, error);
        } else if (type != nullptr && g_str_equal(type, "control")) {
            succeeded = self->process_control(object, error);
        } else {
            error = "Unsupported WebRTC signaling message.";
        }

        if (!succeeded) {
            send_json(
                connection,
                type != nullptr && g_str_equal(type, "control")
                    ? "control-error"
                    : "error",
                "message",
                error.c_str());
        }
        g_object_unref(parser);
    }

    static const gchar* get_string_member(
        JsonObject* object,
        const char* member)
    {
        if (object == nullptr || !json_object_has_member(object, member)) {
            return nullptr;
        }
        JsonNode* value = json_object_get_member(object, member);
        if (value == nullptr || !JSON_NODE_HOLDS_VALUE(value)
            || json_node_get_value_type(value) != G_TYPE_STRING) {
            return nullptr;
        }
        return json_node_get_string(value);
    }

    bool process_offer(const gchar* sdp_text, std::string& error)
    {
        g_object_set(valve, "drop", TRUE, nullptr);
        GstSDPMessage* sdp = nullptr;
        if (gst_sdp_message_new(&sdp) != GST_SDP_OK
            || gst_sdp_message_parse_buffer(
                   reinterpret_cast<const guint8*>(sdp_text),
                   std::strlen(sdp_text),
                   sdp) != GST_SDP_OK) {
            if (sdp != nullptr) {
                gst_sdp_message_free(sdp);
            }
            error = "Could not parse the browser's WebRTC offer.";
            return false;
        }

        guint payload_type = 0;
        if (!select_h264_payload_type(sdp, payload_type, error)) {
            gst_sdp_message_free(sdp);
            return false;
        }
        g_object_set(payloader, "pt", payload_type, nullptr);

        GstWebRTCSessionDescription* offer =
            gst_webrtc_session_description_new(GST_WEBRTC_SDP_TYPE_OFFER, sdp);
        if (!set_description(
                webrtc,
                "set-remote-description",
                offer,
                error)) {
            gst_webrtc_session_description_free(offer);
            return false;
        }
        gst_webrtc_session_description_free(offer);

        GstPromise* answer_promise = gst_promise_new();
        g_signal_emit_by_name(webrtc, "create-answer", nullptr, answer_promise);
        if (gst_promise_wait(answer_promise) != GST_PROMISE_RESULT_REPLIED) {
            gst_promise_unref(answer_promise);
            error = "GStreamer could not create a WebRTC answer.";
            return false;
        }
        const GstStructure* reply = gst_promise_get_reply(answer_promise);
        GstWebRTCSessionDescription* answer = nullptr;
        const bool got_answer = reply != nullptr
            && gst_structure_get(
                reply,
                "answer",
                GST_TYPE_WEBRTC_SESSION_DESCRIPTION,
                &answer,
                nullptr);
        gst_promise_unref(answer_promise);
        if (!got_answer || answer == nullptr) {
            error = "GStreamer returned no WebRTC answer.";
            return false;
        }

        if (!set_description(
                webrtc,
                "set-local-description",
                answer,
                error)) {
            gst_webrtc_session_description_free(answer);
            return false;
        }
        gchar* answer_text = gst_sdp_message_as_text(answer->sdp);
        gst_webrtc_session_description_free(answer);
        if (answer_text == nullptr) {
            error = "GStreamer could not serialize the WebRTC answer.";
            return false;
        }
        send_json(connection, "answer", "sdp", answer_text);
        g_free(answer_text);
        return true;
    }

    bool process_ice(JsonObject* object, std::string& error)
    {
        const gchar* candidate = get_string_member(object, "candidate");
        JsonNode* index_node = object != nullptr
                && json_object_has_member(object, "sdpMLineIndex")
            ? json_object_get_member(object, "sdpMLineIndex")
            : nullptr;
        if (candidate == nullptr || index_node == nullptr
            || !JSON_NODE_HOLDS_VALUE(index_node)
            || json_node_get_value_type(index_node) != G_TYPE_INT64) {
            error = "The WebRTC ICE message is missing a candidate or media index.";
            return false;
        }

        const gint64 index = json_node_get_int(index_node);
        if (index < 0 || index > G_MAXUINT) {
            error = "The WebRTC ICE media index is out of range.";
            return false;
        }
        g_signal_emit_by_name(
            webrtc,
            "add-ice-candidate",
            static_cast<guint>(index),
            candidate);
        return true;
    }

    bool process_control(JsonObject* object, std::string& error)
    {
        GstWebRTCPeerConnectionState state =
            GST_WEBRTC_PEER_CONNECTION_STATE_NEW;
        g_object_get(webrtc, "connection-state", &state, nullptr);
        if (state != GST_WEBRTC_PEER_CONNECTION_STATE_CONNECTED) {
            error = "Browser controls are available after media connects.";
            return false;
        }

        const gchar* action = get_string_member(object, "action");
        if (action == nullptr) {
            error = "The browser control message is missing its action.";
            return false;
        }

        std::string status;
        bool succeeded = false;
        if (g_str_equal(action, "scale-up")) {
            succeeded = adjust_output_scale(processing, 1, status, error);
        } else if (g_str_equal(action, "scale-down")) {
            succeeded = adjust_output_scale(processing, -1, status, error);
        } else if (g_str_equal(action, "flip-horizontal")) {
            succeeded = toggle_horizontal_flip(processing, status);
            if (!succeeded) {
                error = status;
            }
        } else if (g_str_equal(action, "flip-vertical")) {
            succeeded = toggle_vertical_flip(processing, status);
            if (!succeeded) {
                error = status;
            }
        } else if (g_str_equal(action, "invert")) {
            succeeded = toggle_color_inversion(processing, status);
            if (!succeeded) {
                error = status;
            }
        } else {
            error = "Unsupported browser control action.";
            return false;
        }

        if (succeeded) {
            publish_controls(status.c_str());
        }
        return succeeded;
    }

    void publish_controls(const char* status)
    {
        send_control_state(connection, processing, status);
    }

    void publish_input_fps(double frames_per_second)
    {
        send_input_frame_rate(connection, frames_per_second);
    }

    void connect_webrtc_signals()
    {
        ice_handler = g_signal_connect(
            webrtc,
            "on-ice-candidate",
            G_CALLBACK(on_ice_candidate),
            this);
        state_handler = g_signal_connect(
            webrtc,
            "notify::connection-state",
            G_CALLBACK(on_connection_state_changed),
            this);
    }

    bool reset_webrtc()
    {
        if (pipeline == nullptr || webrtc == nullptr || payloader == nullptr) {
            g_printerr("Could not reset the WebRTC peer connection.\n");
            return false;
        }

        if (ice_handler != 0) {
            g_signal_handler_disconnect(webrtc, ice_handler);
            ice_handler = 0;
        }
        if (state_handler != 0) {
            g_signal_handler_disconnect(webrtc, state_handler);
            state_handler = 0;
        }
        if (gst_element_set_state(webrtc, GST_STATE_NULL)
            == GST_STATE_CHANGE_FAILURE) {
            g_printerr("Could not stop the closed WebRTC peer connection.\n");
            return false;
        }
        gst_element_unlink(payloader, webrtc);
        if (!gst_bin_remove(pipeline, webrtc)) {
            g_printerr("Could not remove the closed WebRTC peer connection.\n");
            return false;
        }
        gst_object_unref(webrtc);
        webrtc = nullptr;

        GstElement* replacement =
            gst_element_factory_make("webrtcbin", "web-rtc");
        if (replacement == nullptr) {
            g_printerr("Could not recreate the WebRTC peer connection.\n");
            return false;
        }
        if (!gst_bin_add(pipeline, replacement)) {
            gst_object_unref(replacement);
            g_printerr("Could not add the new WebRTC peer connection.\n");
            return false;
        }
        webrtc = GST_ELEMENT(gst_object_ref(replacement));
        if (!gst_element_link(payloader, webrtc)) {
            gst_bin_remove(pipeline, webrtc);
            gst_object_unref(webrtc);
            webrtc = nullptr;
            g_printerr("Could not relink the WebRTC H.264 payloader.\n");
            return false;
        }
        connect_webrtc_signals();
        if (!gst_element_sync_state_with_parent(webrtc)) {
            g_printerr("Could not restart the WebRTC peer connection.\n");
            return false;
        }
        return true;
    }

    static void handle_closed(
        SoupWebsocketConnection* connection,
        gpointer user_data)
    {
        auto* self = static_cast<Impl*>(user_data);
        if (connection != self->connection) {
            return;
        }
        g_object_set(self->valve, "drop", TRUE, nullptr);
        g_object_unref(self->connection);
        self->connection = nullptr;
        g_print("WebRTC browser disconnected; media branch paused.\n");
        self->reset_webrtc();
    }

    static void on_ice_candidate(
        GstElement*,
        guint mline_index,
        gchar* candidate,
        gpointer user_data)
    {
        auto* self = static_cast<Impl*>(user_data);
        if (self->connection == nullptr) {
            return;
        }
        auto* pending = new PendingIceMessage{
            SOUP_WEBSOCKET_CONNECTION(g_object_ref(self->connection)),
            mline_index,
            candidate
        };
        g_main_context_invoke(
            nullptr,
            deliver_ice_candidate,
            pending);
    }

    static gboolean deliver_ice_candidate(gpointer user_data)
    {
        auto* pending = static_cast<PendingIceMessage*>(user_data);
        send_json(
            pending->connection,
            "ice",
            "candidate",
            pending->candidate.c_str(),
            static_cast<gint>(pending->mline_index));
        g_object_unref(pending->connection);
        delete pending;
        return G_SOURCE_REMOVE;
    }

    static void on_connection_state_changed(
        GObject* object,
        GParamSpec*,
        gpointer user_data)
    {
        auto* self = static_cast<Impl*>(user_data);
        GstWebRTCPeerConnectionState state =
            GST_WEBRTC_PEER_CONNECTION_STATE_NEW;
        g_object_get(object, "connection-state", &state, nullptr);
        g_object_set(
            self->valve,
            "drop",
            state != GST_WEBRTC_PEER_CONNECTION_STATE_CONNECTED,
            nullptr);
    }

    bool start(std::string& error)
    {
        if (pipeline == nullptr || webrtc == nullptr || valve == nullptr
            || payloader == nullptr) {
            error = "The WebRTC preview elements were not provided.";
            return false;
        }
        GError* page_error = nullptr;
        if (!g_file_get_contents(
                WCAM_WEB_PAGE_PATH,
                &web_page,
                &web_page_size,
                &page_error)) {
            error = "Could not load the bundled WebRTC page: "
                + std::string(
                    page_error != nullptr
                        ? page_error->message
                        : "unknown file error")
                + ".";
            g_clear_error(&page_error);
            return false;
        }

        server = soup_server_new(nullptr, nullptr);
        if (server == nullptr) {
            error = "Could not create the local WebRTC web server.";
            return false;
        }
        soup_server_add_handler(server, "/", handle_page, this, nullptr);
        soup_server_add_websocket_handler(
            server,
            "/signal",
            nullptr,
            nullptr,
            handle_websocket,
            this,
            nullptr);
        guint selected_port = 0;
        for (guint port = first_web_port; port <= last_web_port; ++port) {
            GError* listen_error = nullptr;
            if (soup_server_listen_local(
                    server,
                    port,
                    static_cast<SoupServerListenOptions>(0),
                    &listen_error)) {
                selected_port = port;
                break;
            }

            if (listen_error == nullptr
                || !g_error_matches(
                    listen_error,
                    G_IO_ERROR,
                    G_IO_ERROR_ADDRESS_IN_USE)) {
                error = "Could not listen on http://localhost:"
                    + std::to_string(port) + ": "
                    + (listen_error != nullptr
                            ? listen_error->message
                            : "unknown listener error")
                    + ".";
                g_clear_error(&listen_error);
                return false;
            }
            g_clear_error(&listen_error);
        }

        if (selected_port == 0) {
            error = "No available local web port from "
                + std::to_string(first_web_port) + " through "
                + std::to_string(last_web_port) + ".";
            return false;
        }

        connect_webrtc_signals();
        g_print("Web viewer: http://localhost:%u/\n", selected_port);
        return true;
    }
};

wcam_app::WebStreamServer::WebStreamServer(
    GstBin* pipeline,
    GstElement* webrtc,
    GstElement* valve,
    GstElement* payloader,
    PreviewProcessingElements& processing)
    : impl_(std::make_unique<Impl>(
          pipeline,
          webrtc,
          valve,
          payloader,
          processing))
{
}

wcam_app::WebStreamServer::~WebStreamServer() = default;

bool wcam_app::WebStreamServer::start(std::string& error)
{
    return impl_->start(error);
}

void wcam_app::WebStreamServer::dispatch()
{
    while (g_main_context_pending(nullptr)) {
        g_main_context_iteration(nullptr, FALSE);
    }
}

void wcam_app::WebStreamServer::publish_controls(const std::string& status)
{
    impl_->publish_controls(status.c_str());
}

void wcam_app::WebStreamServer::publish_input_fps(double frames_per_second)
{
    impl_->publish_input_fps(frames_per_second);
}
