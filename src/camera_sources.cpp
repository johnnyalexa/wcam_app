#include "wcam_app/camera_sources.hpp"

#include <gst/gst.h>

#include <memory>
#include <utility>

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
        path != nullptr ? path : ""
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
        if (!get_source_info(
                GST_DEVICE(item->data),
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
    CameraSourceInfo& source_info,
    std::string& error)
{
    source_info = {};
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
    if (!get_source_info(device, source_info, error)) {
        return {};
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
