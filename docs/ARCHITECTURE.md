# Architecture

The plan is to run `wcam_app` as a small C++ command-line program in Ubuntu
under WSL2. The webcam stays connected to Windows; PowerShell and USBIPD-WIN
share it with WSL, where Linux exposes it as a V4L2 camera device. The app
will use GStreamer to read and display the video.

The same executable can be started with different arguments for normal
preview, resolution selection, color inversion, or horizontal and vertical
flip tests. With no arguments, it uses the camera's default settings.

```mermaid
flowchart LR
    camera["Laptop webcam"] --> powershell["Windows PowerShell<br/>USBIPD-WIN shares camera"]
    powershell --> wsl["WSL2<br/>Ubuntu Linux<br/>V4L2 device, e.g. /dev/video0"]
    wsl --> app["wcam_app<br/>C++ command-line app"]
    args["Command-line arguments<br/>select run and test options"] --> app
    app --> gst["GStreamer<br/>capture and decode"]
    gst --> transform["Normal preview or<br/>scale / invert / flip"]
    transform --> display["Native window<br/>WSLg screen sink"]
    transform -. "H.264 path not decided" .-> encoder["H.264 encoder"]
```

The H.264 relationship is still open: should the app encode and then decode
the video before displaying it, or encode a separate branch while displaying
the processed frames? Native display is part of the first release; browser
delivery is future work.

This diagram describes the intended design, not the current implementation.
Today, `main.cpp` parses options and prints the actions they request. It does
not open the camera or process video.

## Command-line options

- `--help` prints usage.
- `--input get` lists GStreamer-discovered video sources. `--input set INDEX`
  requests a 1-based entry from that list. The first discovered source will be
  the default when no input is specified.
- `--resolution get` lists the simulated modes 320x240 and 640x480.
- `--resolution set WIDTHxHEIGHT` reports the requested mode if it is one of
  those two sizes. Either lowercase `x` or uppercase `X` is accepted. The list
  is hard-coded; camera capabilities are not queried.
- `--flip-vertically`, `--flip-horizontally`, and `--invert` report the
  requested transformations. They can be combined.
- With no options, the app reports that it would start a normal preview using
  the camera's default settings.

These options only report intent for now. They do not create a GStreamer
pipeline or apply camera settings and transformations.

### Camera source discovery

The app uses GStreamer's `GstDeviceMonitor` with the `Video/Source` class to
enumerate sources, instead of treating an arbitrary `/dev/videoN` node as the
user-facing camera choice. It adds the class filter, starts the monitor, waits
for the initial scan to complete on GStreamer 1.28 and newer, and then reads
the monitor's device list. The list shows a display name and, when available,
the `device.path` property for diagnostics. `--input set` takes the numbered
list entry; the number is only valid for the current enumeration and may
change when devices are connected or removed.

On Linux, GStreamer's `v4l2deviceprovider` (from `gst-plugins-good`) discovers
Video4Linux2 capture sources. `lsusb` reports USB hardware, while the GStreamer
provider probes video-source devices such as `/dev/video0`; a USB camera being
present does not guarantee that the current user can access its video nodes.
For nodes owned by `root:video` with mode `0660`, the user needs appropriate
permissions, commonly by being a member of the `video` group. If device nodes
exist but `--input get` lists none, check these permissions and that the
GStreamer `video4linux2` plugin is installed (`gst-inspect-1.0 v4l2src` shows
the plugin and its `v4l2src` element; `v4l2deviceprovider` is a device-provider
factory, not an element).
The interactive `make setup` workflow offers an opt-in to add the invoking
account to `video`; this is not done by `make build`, and the account must
start a new login session for the membership to take effect.

These shell commands are useful when diagnosing what each Linux layer sees:

```bash
lsusb
v4l2-ctl --list-devices
ls -l /dev/video*
udevadm info --query=property --name=/dev/video0
```

`lsusb` shows USB devices, `v4l2-ctl` maps V4L2 camera names to video nodes,
`ls -l` shows node ownership and permissions, and `udevadm` shows metadata for
one node. These are troubleshooting commands only; the app does not execute
them or parse their output. Its C++ implementation uses GStreamer's
`GstDeviceMonitor` and `GstDevice` APIs described below. The GStreamer display
name may differ from the USB vendor/product label.

The user-facing name comes from `gst_device_get_display_name()`. The optional
path is read from the provider-specific properties returned by
`gst_device_get_properties()` using the `device.path` key. `GstDevice` can also
provide supported media capabilities through `gst_device_get_caps()`; the
current prototype does not yet query those capabilities. When capture is
implemented, `gst_device_create_element()` can create a configured source
element from the selected device rather than rebuilding selection from its
path.

A physical camera can expose more than one capture-capable source. Such sources
may appear as separate entries; `lsusb` identifies USB hardware but does not
by itself identify which video source the application can open. When preview
is implemented, the selected GStreamer device will be used to create the
pipeline's source element.

References:

- [GstDeviceMonitor](https://gstreamer.freedesktop.org/documentation/gstreamer/gstdevicemonitor.html)
  documents class filters, starting/stopping the monitor, and reading the
  initial device list through `gst_device_monitor_add_filter()`,
  `gst_device_monitor_start()`, and `gst_device_monitor_get_devices()`.
- [GstDevice](https://gstreamer.freedesktop.org/documentation/gstreamer/gstdevice.html)
  documents display names, capabilities, properties, and creating a configured
  source element through `gst_device_get_display_name()`,
  `gst_device_get_properties()`, `gst_device_get_caps()`, and
  `gst_device_create_element()`.
- [v4l2src](https://gstreamer.freedesktop.org/documentation/video4linux2/v4l2src.html)
  documents GStreamer's V4L2 video capture source and the Linux provider used
  to discover capture nodes.

## Building and testing

CMake will do the actual build. A small top-level Makefile provides
shortcuts for the common workflow:

- `make setup` explicitly installs the required Linux packages. It requests
  administrator permission and is never run automatically by a build.
- `make build` configures and builds the app. It checks for CMake, pkg-config,
  and GStreamer development files, and points to `make setup` if any are missing.
- `make clean` removes compiled outputs but keeps the CMake configuration.
- `make test` builds the app and runs its CLI integration checks through CTest.
- `make inverted-test` is planned for when video processing is implemented.

The `setup`, `build`, `clean`, and `test` targets are implemented. Camera
capture, video processing, and the inverted-video test remain future work.
