# Architecture

`wcam_app` is a C++17 command-line application that uses GStreamer to capture,
transform, encode, and output camera video. It runs on Linux, including under
WSL2 when a camera is attached as a V4L2 device.

The default mode decodes the processed H.264 stream for display in a native
window. The optional `--web` mode replaces that window with a browser viewer
connected over WebRTC. Without an explicit resolution, the app prefers
960x540, then 640x480, when supported; otherwise it uses the camera's default
mode.

```mermaid
flowchart LR
    camera["Laptop webcam"] --> powershell["Windows PowerShell<br/>USBIPD-WIN shares camera"]
    powershell --> wsl["WSL2<br/>Ubuntu Linux<br/>V4L2 device, e.g. /dev/video0"]
    wsl --> app["wcam_app<br/>C++ command-line app"]
    args["Command-line arguments<br/>select run and test options"] --> app
    app --> gst["GStreamer<br/>capture and decode"]
    gst --> transform["Scale / invert / flip"]
    transform --> encoder["H.264 encode and parse"]
    encoder --> decoder["H.264 decode<br/>(default mode)"]
    decoder --> display["Native window<br/>WSLg screen sink"]
    encoder --> rtp["RTP packetization"]
    rtp --> rtc["WebRTC"]
    rtc --> browser["Browser video viewer"]
    app --> server["Embedded HTTP / WebSocket server<br/>localhost:8080 or next free port"]
    server --> browser
```

The embedded server is started by the app in `--web` mode. It serves the page
and handles WebSocket signaling at `/signal`; a separate HTTP server is not
needed. The browser page reports playback FPS by counting frames presented by
its video element. That browser-side rate is not the camera capture FPS and
does not set or guarantee a target frame rate.

Camera discovery, capture-size selection, output scaling, inversion, flips,
H.264 encoding, native display, and optional browser delivery are implemented.

## Command-line options

- `--help` prints usage.
- `--input get` lists GStreamer-discovered video sources. `--input set INDEX`
  starts a live preview from a 1-based entry in that list. With no options, the
  first discovered source is previewed.
- `--resolution get` lists the discrete capture sizes advertised by the first
  camera.
- `--resolution set WIDTHxHEIGHT` starts a preview at the requested camera
  capture size, provided the selected camera advertises compatible caps.
  Either lowercase `x` or uppercase `X` is accepted. For caps expressed as
  ranges, `set` still checks the requested exact size even though `get` only
  lists discrete sizes.
- `--flip-vertically`, `--flip-horizontally`, and `--invert` apply the
  requested transformations to a live preview. They can be combined with
  each other, `--input set`, and `--resolution set`.
- `--web` starts the embedded local web server and WebRTC output, replacing
  the native display sink. It uses port 8080 or the next available port and
  prints the URL; open it and select **Connect** to view the stream.
- When stdin is a terminal, `+` and `-` zoom the image by 10% per press around
  the center of a fixed preview area, `h`/`v` toggle flips, `i` toggles
  inversion, `q` quits, and `?` prints controls. Enlargement is cropped
  symmetrically; reduction is centered with black borders. The scale preserves
  aspect ratio to the nearest even dimensions and is bounded to 25%-400% of
  the negotiated input size.

The no-option path previews the first source, preferring 960x540 and then
640x480 when those sizes are advertised. These are the largest tested modes
for the current camera; 960x540 has some gray lines, but is retained as the
default by user choice. If neither preferred size is supported, the preview
leaves the camera's default format and size unconstrained. `--input set`
selects another source, and `--resolution set` overrides the preferred mode
with a requested capture size. Transformation flags select the initial
processing state; interactive keys can change scaling and transformations
while the pipeline is running.
For terminal sessions, the preview switches stdin to non-canonical,
no-echo mode and polls it alongside the GStreamer bus. The original terminal
settings are restored when preview exits.

### Camera capture and processing

The selected `GstDevice` creates a configured source element using
`gst_device_create_element()`. With no explicit resolution request, the
pipeline tries 960x540 and then 640x480, applying the first advertised size
through a capture `capsfilter`. JPEG is preferred when the camera advertises
that size; otherwise raw-video caps are used. If neither preferred size is
available, the pipeline connects the source to `decodebin`, then
`videoconvert`, allowing GStreamer to negotiate the default format and size.
An explicit resolution request similarly constrains capture to that size.
This follows the validated camera path and avoids the corrupted YUYV frames
reported in the capture tests. For an explicit or preferred JPEG mode, the
pipeline uses `jpegdec` directly; raw modes go directly to `videoconvert`.
Optional horizontal and vertical flipping use `videoflip`. Color inversion
converts to RGBA, applies `frei0r-filter-invert0r`, and converts the result
back to a display-compatible format. When interactive inversion is available,
the RGBA stream is split into raw and inverted branches; a valve avoids
processing the inverted branch while disabled, and an `input-selector` switches
the output between them. On runtime enable, the app opens the valve and waits
for negotiated RGBA caps before selecting the inverted branch. For interactive
previews, that stream feeds one
`compositor` sink pad. The pad's width and height scale the image, while its
`xpos` and `ypos` center it in the preview: enlargement extends beyond the
fixed viewport and is cropped; reduction leaves black borders. A capsfilter
after the compositor keeps the displayed area at the negotiated input size.
Interactive `+`/`-` updates the compositor pad geometry by reciprocal 10%
steps, preserving aspect ratio and rounding dimensions to the nearest even
number. The scale factor is bounded from 25% to 400%. This changes image size
within the preview, not camera capture resolution. When multiple transforms
are requested, the flip stage follows inversion and the viewport compositor.
This keeps flipping effective whichever inversion branch is selected and
preserves the fixed preview dimensions.

Processed frames then pass through `x264enc` and `h264parse`. The default mode
decodes the H.264 stream back to raw video and displays it through the selected
native sink. In `--web` mode, the encoded stream is packetized as RTP and sent
through `webrtcbin`; the native decoder and display sink are not started.

To avoid the OpenGL/Zink initialization errors seen in WSLg, the app prefers
`ximagesink` when `DISPLAY` is set, and `waylandsink` when only
`WAYLAND_DISPLAY` is set. It falls back to `autovideosink` if the preferred
element is unavailable. Ctrl+C stops the pipeline.

The capture and processing stages select supported camera sizes and apply
optional flipping, color inversion, and output scaling before the selected
H.264 output path.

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
The `make setup` workflow adds the invoking account to `video` automatically
and checks read/write access to `/dev/video*` devices. If a fresh process can
access a device but the setup shell cannot, interactive setup starts a fresh
login shell without shutting down WSL. Missing device nodes or access denied
even in a fresh process are reported separately. Non-interactive setup prints
a command to start a fresh login shell manually. This is not done by
`make build`.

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
`gst_device_get_properties()` using the `device.path` key. The app queries
supported media capabilities through `gst_device_get_caps()`. It extracts
discrete width and height values from raw-video and JPEG caps for
`--resolution get`; integer ranges are not expanded into a potentially huge
list. `--resolution set` constructs exact-size caps for the request and
intersects them with the selected device's capabilities using
`gst_caps_intersect_full()` before using the result as the `capsfilter`
constraint. This checks support without relying on a hard-coded resolution
list or issuing V4L2 ioctls directly.
`gst_device_create_element()` creates the configured source element used by
the selected preview, rather than rebuilding selection from its path.

A physical camera can expose more than one capture-capable source. Such sources
may appear as separate entries; `lsusb` identifies USB hardware but does not
by itself identify which video source the application can open. When preview
starts, the selected GStreamer device creates the pipeline's source element.

### GStreamer APIs and libraries

The application uses GStreamer's C API directly from C++. CMake discovers the
`gstreamer-1.0` and `gstreamer-base-1.0` pkg-config modules and links them
through the imported `PkgConfig::GSTREAMER` target. The test target also uses
`gstreamer-app-1.0` for appsink-based synthetic-frame checks. These targets
supply the GStreamer headers and link dependencies, including the GLib/GObject
APIs used by calls such as `g_object_set()` and `g_signal_connect()`. The entry point calls
`gst_init(&argc, &argv)` before using GStreamer.

The implementation uses these APIs:

| Purpose | GStreamer API | Use in this application |
|---|---|---|
| Discover cameras | `GstDeviceMonitor` | Filter for `Video/Source`, start the monitor, retrieve devices, and stop it through RAII cleanup. |
| Read camera information | `GstDevice` | Read the display name and provider properties; `device.path` is shown as diagnostic metadata. |
| Query and constrain modes | `GstCaps` | Read `gst_device_get_caps()`, construct exact-size JPEG or raw-video caps, and use `gst_caps_intersect_full()` to confirm the requested size is advertised. |
| Create the capture source | `gst_device_create_element()` | Create the provider-configured source element for the selected device; the app does not construct `v4l2src` from a hard-coded `/dev/videoN` path. |
| Build and link the pipeline | `GstElement`, `GstBin`, and `GstPad` | Create the pipeline and elements, add them to the bin, link fixed pads, and connect `decodebin`'s `pad-added` signal for the default-format preview. |
| Flip video | `videoflip` plugin | Apply horizontal, vertical, or combined flips after converting decoded frames to raw video. |
| Invert colors | `frei0r-filter-invert0r` plugin | Convert raw video to RGBA, invert color channels, then convert to the sink-compatible output format. |
| Scale image in preview | `compositor` and `capsfilter` | Adjust `GstCompositorPad` geometry to scale and center image content within a fixed preview area; the capture mode is unchanged. |
| Start, monitor, and stop playback | `GstBus` and element state APIs | Set the pipeline to `PLAYING`, poll the bus for error/end-of-stream messages, and set it to `NULL` during cleanup. |

GStreamer libraries and GStreamer plugins are separate parts of the runtime.
The linked library provides the API; element factories such as `v4l2src`,
`decodebin`, `jpegdec`, `videoconvert`, `capsfilter`, and the display sinks are
loaded from installed plugins at runtime. The default preview uses `decodebin`
to select a decoder based on negotiated caps. An explicit JPEG mode uses
`jpegdec`; an explicit raw-video mode links directly to `videoconvert`.
`ximagesink` is preferred for X11/WSLg, `waylandsink` for Wayland-only
sessions, and `autovideosink` is the fallback.
Transform filters are runtime plugins: `videoflip` is provided by GStreamer
good plugins, while the inversion filter requires GStreamer bad plugins and
Frei0r plugins.

Use `gst-inspect-1.0 <factory>` to check whether a runtime element is installed
and to inspect its supported pad caps, for example:

```bash
gst-inspect-1.0 v4l2src
gst-inspect-1.0 jpegdec
gst-inspect-1.0 decodebin
gst-inspect-1.0 videoconvert
gst-inspect-1.0 videoflip
gst-inspect-1.0 compositor
gst-inspect-1.0 videoscale
gst-inspect-1.0 frei0r-filter-invert0r
gst-inspect-1.0 ximagesink
gst-inspect-1.0 waylandsink
```

The app does not call `libv4l2` directly or issue V4L2 ioctls. V4L2 is the
Linux camera interface used by GStreamer's video-source provider; the app
uses `GstDeviceMonitor`, `GstDevice`, caps negotiation, and pipeline elements
instead. `v4l2-ctl` and `lsusb` remain external troubleshooting tools.

References:

- [GStreamer application development overview](https://gstreamer.freedesktop.org/documentation/application-development/)
  describes the pipeline, element, pad, and bus model used by the preview.
- [GstDeviceMonitor](https://gstreamer.freedesktop.org/documentation/gstreamer/gstdevicemonitor.html)
  documents class filters, starting/stopping the monitor, and reading the
  initial device list through `gst_device_monitor_add_filter()`,
  `gst_device_monitor_start()`, and `gst_device_monitor_get_devices()`.
- [GstDevice](https://gstreamer.freedesktop.org/documentation/gstreamer/gstdevice.html)
  documents display names, capabilities, properties, and creating a configured
  source element through `gst_device_get_display_name()`,
  `gst_device_get_properties()`, `gst_device_get_caps()`, and
  `gst_device_create_element()`.
- [GstCaps](https://gstreamer.freedesktop.org/documentation/gstreamer/gstcaps.html)
  documents media capabilities, exact-size caps, and intersection.
- [GstBus](https://gstreamer.freedesktop.org/documentation/gstreamer/gstbus.html)
  documents pipeline messages used to report playback errors and end of stream.
- [GstElement](https://gstreamer.freedesktop.org/documentation/gstreamer/gstelement.html)
  documents element state changes and pipeline element management.
- [GstPad](https://gstreamer.freedesktop.org/documentation/gstreamer/gstpad.html)
  documents pads and linking, including the dynamic pads emitted by `decodebin`.
- [v4l2src](https://gstreamer.freedesktop.org/documentation/video4linux2/v4l2src.html)
  documents GStreamer's V4L2 video capture source and the Linux provider used
  to discover capture nodes.
- [decodebin](https://gstreamer.freedesktop.org/documentation/playback/decodebin.html)
  documents automatic decoding of compressed camera formats.
- [videoconvert](https://gstreamer.freedesktop.org/documentation/videoconvertscale/videoconvert.html)
  documents conversion between raw video formats.
- [autovideosink](https://gstreamer.freedesktop.org/documentation/autodetect/autovideosink.html)
  documents the fallback automatic video-sink selection.
- [ximagesink](https://gstreamer.freedesktop.org/documentation/ximagesink/#ximagesink-page)
  documents the X11 display sink used for WSLg's X display.
- [waylandsink](https://gstreamer.freedesktop.org/documentation/waylandsink/#waylandsink-page)
  documents the native Wayland display sink.

## Building and testing

CMake will do the actual build. A small top-level Makefile provides
shortcuts for the common workflow:

- `make setup` explicitly installs the required Linux packages. It requests
  administrator permission and is never run automatically by a build. On WSL
  it offers to attach the configured camera after package installation.
- `make attach-camera` invokes the Windows USBIPD-WIN helper to attach the
  camera without reinstalling Linux packages.
- `make detach-camera` returns the attached camera to Windows.
- `make build` configures and builds the app. It checks for CMake, pkg-config,
  and GStreamer development files, and points to `make setup` if any are missing.
- `make clean` removes compiled outputs but keeps the CMake configuration.
- `make test` builds the app and runs CLI integration checks plus a
camera/display-independent video-processing integration test through CTest.
The latter feeds synthetic frames into the same processing chain as the app and
checks the output caps observed at an appsink; it is not a unit test.

The `setup`, `attach-camera`, `detach-camera`, `build`, `clean`, and `test`
targets are implemented. Automated tests cover CLI behavior, interactive
control messages, and synthetic video processing. The browser WebRTC path and
its playback FPS indicator do not yet have automated browser tests; the stream
and controls have been checked manually in a local browser.
