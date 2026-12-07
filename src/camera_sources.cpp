#include "wcam_app/camera_sources.hpp"

#include <gst/gst.h>

#include <memory>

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

}

bool wcam_app::discover_camera_sources(
    std::vector<CameraSourceInfo>& sources,
    std::string& error)
{
    sources.clear();
    error.clear();

    std::unique_ptr<GstDeviceMonitor, MonitorDeleter> monitor(
        gst_device_monitor_new());
    if (!monitor) {
        error = "GStreamer could not create a camera device monitor.";
        return false;
    }

    if (gst_device_monitor_add_filter(monitor.get(), "Video/Source", nullptr) == 0) {
        error = "No GStreamer video-source provider is available.";
        return false;
    }

    if (!gst_device_monitor_start(monitor.get())) {
        error = "GStreamer could not start camera device monitoring.";
        return false;
    }
    monitor.get_deleter().started = true;

#if GST_CHECK_VERSION(1, 28, 0)
    std::unique_ptr<GstBus, BusDeleter> bus(
        gst_device_monitor_get_bus(monitor.get()));
    if (!bus) {
        error = "GStreamer could not get the camera device-monitor bus.";
        return false;
    }

    std::unique_ptr<GstMessage, MessageDeleter> startup_message(
        gst_bus_timed_pop_filtered(
            bus.get(),
            10 * GST_SECOND,
            static_cast<GstMessageType>(
                GST_MESSAGE_DEVICE_MONITOR_STARTED | GST_MESSAGE_ERROR)));
    if (!startup_message) {
        error = "Timed out waiting for GStreamer camera discovery to finish.";
        return false;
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
        return false;
    }
#endif

    std::unique_ptr<GList, DeviceListDeleter> devices(
        gst_device_monitor_get_devices(monitor.get()));

    for (GList* item = devices.get(); item != nullptr; item = item->next) {
        auto* device = GST_DEVICE(item->data);
        std::unique_ptr<gchar, DisplayNameDeleter> display_name(
            gst_device_get_display_name(device));
        if (!display_name || display_name.get()[0] == '\0') {
            error = "GStreamer found a video source without a display name.";
            sources.clear();
            return false;
        }

        std::unique_ptr<GstStructure, PropertiesDeleter> properties(
            gst_device_get_properties(device));
        const gchar* path = properties
            ? gst_structure_get_string(properties.get(), "device.path")
            : nullptr;

        sources.push_back({
            display_name.get(),
            path != nullptr ? path : ""
        });
    }

    return true;
}
