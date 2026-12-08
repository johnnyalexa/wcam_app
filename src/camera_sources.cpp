#include "wcam_app/camera_sources.hpp"

#include <gst/gst.h>

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

struct MonitorDeleter {
    bool started = false;

    void operator()(GstDeviceMonitor* monitor) const noexcept
    {
        if (monitor != nullptr) {
            if (started) {
                gst_device_monitor_stop(monitor);
            }
            gst_object_unref(monitor);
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

struct DeviceListDeleter {
    void operator()(GList* devices) const noexcept
    {
        g_list_free_full(devices, [](gpointer device) {
            gst_object_unref(device);
        });
    }
};

struct DisplayNameDeleter {
    void operator()(gchar* display_name) const noexcept
    {
        g_free(display_name);
    }
};

struct PropertiesDeleter {
    void operator()(GstStructure* properties) const noexcept
    {
        if (properties != nullptr) {
            gst_structure_free(properties);
        }
    }
};

using DeviceMonitor = std::unique_ptr<GstDeviceMonitor, MonitorDeleter>;
using DeviceList = std::unique_ptr<GList, DeviceListDeleter>;

std::string describe_resolution(wcam_app::CameraResolution resolution)
{
    return std::to_string(resolution.width) + "x"
        + std::to_string(resolution.height);
}

wcam_app::CameraSourceCaps create_resolution_caps(
    GstCaps* device_caps,
    wcam_app::CameraResolution resolution)
{
    if (device_caps == nullptr
        || gst_caps_is_any(device_caps)
        || gst_caps_is_empty(device_caps)) {
        return {};
    }

    constexpr const char* preferred_formats[] = {"image/jpeg", "video/x-raw"};
    for (const char* media_type : preferred_formats) {
        wcam_app::CameraSourceCaps requested_caps(gst_caps_new_empty());
        if (!requested_caps) {
            return {};
        }

        GstStructure* structure = gst_structure_new(
            media_type,
            "width",
            G_TYPE_INT,
            resolution.width,
            "height",
            G_TYPE_INT,
            resolution.height,
            nullptr);
        gst_caps_append_structure_full(
            requested_caps.get(),
            structure,
            gst_caps_features_new_any());

        wcam_app::CameraSourceCaps supported_caps(gst_caps_intersect_full(
            requested_caps.get(),
            device_caps,
            GST_CAPS_INTERSECT_FIRST));
        if (supported_caps && !gst_caps_is_empty(supported_caps.get())) {
            return supported_caps;
        }
    }
    return {};
}

void collect_integer_values(const GValue* value, std::vector<int>& values)
{
    if (value == nullptr) {
        return;
    }

    if (G_VALUE_HOLDS_INT(value)) {
        const int dimension = g_value_get_int(value);
        if (dimension > 0) {
            values.push_back(dimension);
        }
        return;
    }

    if (GST_VALUE_HOLDS_LIST(value)) {
        const guint count = gst_value_list_get_size(value);
        for (guint index = 0; index < count; ++index) {
            collect_integer_values(
                gst_value_list_get_value(value, index),
                values);
        }
    }
}

std::vector<wcam_app::CameraResolution> get_supported_resolutions(
    GstCaps* device_caps)
{
    std::vector<wcam_app::CameraResolution> resolutions;
    if (device_caps == nullptr
        || gst_caps_is_any(device_caps)
        || gst_caps_is_empty(device_caps)) {
        return resolutions;
    }

    std::set<std::pair<int, int>> seen;
    const guint structure_count = gst_caps_get_size(device_caps);
    for (guint index = 0; index < structure_count; ++index) {
        const GstStructure* structure = gst_caps_get_structure(device_caps, index);
        const gchar* media_type = gst_structure_get_name(structure);
        if (!g_str_has_prefix(media_type, "video/")
            && !g_str_equal(media_type, "image/jpeg")) {
            continue;
        }

        std::vector<int> widths;
        std::vector<int> heights;
        collect_integer_values(
            gst_structure_get_value(structure, "width"),
            widths);
        collect_integer_values(
            gst_structure_get_value(structure, "height"),
            heights);
        for (const int width : widths) {
            for (const int height : heights) {
                const wcam_app::CameraResolution resolution{width, height};
                if (!create_resolution_caps(device_caps, resolution)
                    || !seen.emplace(width, height).second) {
                    continue;
                }
                resolutions.push_back(resolution);
            }
        }
    }

    std::sort(
        resolutions.begin(),
        resolutions.end(),
        [](const auto& left, const auto& right) {
            return std::pair{left.width, left.height}
                < std::pair{right.width, right.height};
        });
    return resolutions;
}

DeviceMonitor start_camera_device_monitor(std::string& error)
{
    DeviceMonitor monitor(gst_device_monitor_new());
    if (!monitor) {
        error = "GStreamer could not create a camera device monitor.";
        return {};
    }

    if (gst_device_monitor_add_filter(monitor.get(), "Video/Source", nullptr) == 0) {
        error = "No GStreamer video-source provider is available.";
        return {};
    }

    if (!gst_device_monitor_start(monitor.get())) {
        error = "GStreamer could not start camera device monitoring.";
        return {};
    }
    monitor.get_deleter().started = true;

#if GST_CHECK_VERSION(1, 28, 0)
    std::unique_ptr<GstBus, BusDeleter> bus(
        gst_device_monitor_get_bus(monitor.get()));
    if (!bus) {
        error = "GStreamer could not get the camera device-monitor bus.";
        return {};
    }

    std::unique_ptr<GstMessage, MessageDeleter> startup_message(
        gst_bus_timed_pop_filtered(
            bus.get(),
            10 * GST_SECOND,
            static_cast<GstMessageType>(
                GST_MESSAGE_DEVICE_MONITOR_STARTED | GST_MESSAGE_ERROR)));
    if (!startup_message) {
        error = "Timed out waiting for GStreamer camera discovery to finish.";
        return {};
    }
    if (GST_MESSAGE_TYPE(startup_message.get()) == GST_MESSAGE_ERROR) {
        GError* gst_error = nullptr;
        gchar* debug = nullptr;
        gst_message_parse_error(startup_message.get(), &gst_error, &debug);
        error = "GStreamer camera discovery failed";
        if (gst_error != nullptr) {
            error += ": ";
            error += gst_error->message;
            g_error_free(gst_error);
        }
        g_free(debug);
        return {};
    }
#endif

    return monitor;
}

DeviceList get_camera_devices(GstDeviceMonitor* monitor)
{
    return DeviceList(gst_device_monitor_get_devices(monitor));
}

bool get_source_info(
    GstDevice* device,
    GstCaps* device_caps,
    wcam_app::CameraSourceInfo& source_info,
    std::string& error)
{
    std::unique_ptr<gchar, DisplayNameDeleter> display_name(
        gst_device_get_display_name(device));
    if (!display_name || display_name.get()[0] == '\0') {
        error = "GStreamer found a video source without a display name.";
        return false;
    }

    std::unique_ptr<GstStructure, PropertiesDeleter> properties(
        gst_device_get_properties(device));
    const gchar* path = properties
        ? gst_structure_get_string(properties.get(), "device.path")
        : nullptr;

    source_info = {
        display_name.get(),
        path != nullptr ? path : "",
        get_supported_resolutions(device_caps)
    };
    return true;
}

}

bool wcam_app::discover_camera_sources(
    std::vector<CameraSourceInfo>& sources,
    std::string& error)
{
    sources.clear();
    error.clear();

    DeviceMonitor monitor = start_camera_device_monitor(error);
    if (!monitor) {
        return false;
    }

    DeviceList devices = get_camera_devices(monitor.get());
    for (GList* item = devices.get(); item != nullptr; item = item->next) {
        CameraSourceInfo source_info;
        auto* device = GST_DEVICE(item->data);
        CameraSourceCaps device_caps(gst_device_get_caps(device));
        if (!get_source_info(
                device,
                device_caps.get(),
                source_info,
                error)) {
            sources.clear();
            return false;
        }
        sources.push_back(std::move(source_info));
    }

    return true;
}

wcam_app::CameraSourceElement wcam_app::create_camera_source_element(
    std::size_t index,
    const std::optional<CameraResolution>& requested_resolution,
    const std::vector<CameraResolution>& preferred_resolutions,
    CameraSourceInfo& source_info,
    std::optional<CameraResolution>& effective_resolution,
    CameraSourceCaps& resolution_caps,
    std::string& error)
{
    source_info = {};
    effective_resolution.reset();
    resolution_caps.reset();
    error.clear();

    DeviceMonitor monitor = start_camera_device_monitor(error);
    if (!monitor) {
        return {};
    }

    DeviceList devices = get_camera_devices(monitor.get());
    if (!devices) {
        error = "No camera input sources were found. Connect a camera or run "
            "'--input get' to inspect available sources.";
        return {};
    }

    GList* selected = devices.get();
    for (std::size_t current_index = 0;
         selected != nullptr && current_index < index;
         ++current_index) {
        selected = selected->next;
    }

    if (selected == nullptr) {
        error = "Input index is not in the current camera list. Run '--input get'.";
        return {};
    }

    auto* device = GST_DEVICE(selected->data);
    CameraSourceCaps device_caps(gst_device_get_caps(device));
    if (!get_source_info(device, device_caps.get(), source_info, error)) {
        return {};
    }

    if (requested_resolution.has_value()) {
        resolution_caps = create_resolution_caps(
            device_caps.get(),
            *requested_resolution);
        if (!resolution_caps) {
            error = "Camera '" + source_info.display_name
                + "' does not advertise resolution "
                + describe_resolution(*requested_resolution) + ".";
            source_info = {};
            return {};
        }
        effective_resolution = requested_resolution;
    } else {
        for (const CameraResolution preferred_resolution
             : preferred_resolutions) {
            resolution_caps = create_resolution_caps(
                device_caps.get(),
                preferred_resolution);
            if (resolution_caps) {
                effective_resolution = preferred_resolution;
                break;
            }
        }
    }

    GstElement* source = gst_device_create_element(device, "camera-source");
    if (source == nullptr) {
        error = "GStreamer could not create a source element for '"
            + source_info.display_name + "'.";
        source_info = {};
        return {};
    }

    return CameraSourceElement(source);
}
