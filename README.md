# wcam_app

wcam_app is a C++17 real-time video processing application for Linux. It is
initially being developed and validated under WSL2 with a V4L2 camera.

## TL;DR

On Ubuntu or Debian, from the project directory:

```bash
make setup
make build
```

Setup installs prerequisites and, on WSL, offers to attach a USB camera. Native
Linux does not need the WSL attachment step.

Then choose one:

```bash
make test                                      # run the automated test suite
./build/wcam_app --resolution set 640x480     # local preview
./build/wcam_app --resolution set 640x480 --web # browser preview
```

For browser preview, open the URL printed by the app (normally
`http://127.0.0.1:8080/`) and select **Connect**. The requested resolution
must be supported by the camera. The automated tests do not cover every
requirement or exercise the browser.

Run `make` or `make help` to list all available Make targets.

## Overview

`wcam_app` captures live video from a camera with GStreamer, applies optional
image transforms, and sends the result either to a local display or to one
browser viewer over WebRTC. It can select a camera and a supported capture
resolution, flip or invert the image, and interactively scale the output.
Raw camera input bypasses decoding; compressed input such as MJPEG is decoded
to raw frames. `videoconvert` then adapts their pixel format for processing—it
is not a decoder. The app encodes processed frames as H.264. Local preview
decodes that H.264 stream for display, while `--web` sends it to the browser
over WebRTC.

The main video path is:

![Video path with GStreamer API and element notes](docs/video-path.svg)

The camera note lists GStreamer API calls; the decode and transform notes name
GStreamer elements. `videoconvert` changes raw pixel formats; the separate
transform elements perform inversion, scaling, and flipping.
FPS values are live measurements, not recorded video data: local preview
draws both input and sink FPS onto frames before the display sink, while the
browser shows input and browser-presented FPS separately on the page.

End-to-end frame-rate preservation has not yet been benchmarked. The app
reports camera-input FPS and the browser-presented FPS or local display-sink
FPS as separate measurements.

## Dependencies

- Ubuntu 20.04 or a compatible Linux distribution
- CMake 3.16 or newer
- A C++17 compiler such as GCC or Clang
- GStreamer 1.16 or newer development packages and runtime plugins
- H.264 runtime plugins: `x264enc`, `h264parse`, and `avdec_h264` (installed
  by `make setup`)
- WebRTC plugins and development libraries for the optional `--web` feature
  (installed by `make setup`)
- pkg-config, Make, USB utilities (`lsusb`), and V4L2 utilities

On Ubuntu or Debian, install the build and runtime dependencies with:

```bash
make setup
```

This explicitly runs `apt-get update` and installs the required packages with
administrator permission. It also adds the current account to the `video`
group for camera access, then checks group membership and read/write access to
available `/dev/video*` devices. If a fresh process can access the camera but
the current shell cannot, interactive setup starts a fresh login shell in the
same working directory and preserves the WSL Windows executable path; run
`exit` to return to the original shell. This avoids shutting down WSL. If the
device nodes are missing or inaccessible even to a fresh process, setup
reports that separately. Non-interactive setup prints a command to start a
fresh login shell manually. The build will not install packages or change
group membership automatically. When run in WSL, setup separately offers to
attach a USB webcam to WSL; accepting may display a Windows administrator
prompt if USBIPD-WIN needs to share the device.

## Reattach a camera to WSL

After restarting Windows, open an Ubuntu/WSL terminal and leave it running.
From the project directory in that terminal, run:

```bash
make attach-camera
```

If one camera is detected, the script selects it automatically. If multiple
cameras are detected (for example, both a built-in and an external webcam), it
prompts you to choose, instead of automatically selecting the built-in camera.
You can also specify a device directly using its current BUSID:

```bash
make attach-camera BUSID=3-2
```

To detach, the script lists only devices currently attached to WSL and
automatically selects the device if there is just one. Use the same BUSID form
to detach a particular camera when multiple devices are attached:

```bash
make detach-camera BUSID=3-2
```

If the webcam is not shared yet, attaching it may display a Windows
administrator prompt to allow USBIPD-WIN to share it. The WSL helper also
loads the UVC driver, starts udev if needed, waits up to three seconds for a
V4L2 device node to appear, and applies video-device permissions so GStreamer
can discover the camera.

To pass a BUSID directly to the PowerShell script, use:

```bash
powershell.exe -NoProfile -ExecutionPolicy Bypass \
  -File "$(wslpath -w scripts/setup-wsl-camera.ps1)" -BusId 1-6
```

Verify the camera from Ubuntu with `lsusb` or `./build/wcam_app --input get`.

To return the camera to Windows, run:

```bash
make detach-camera
```

## Building

Configure and build with:

```bash
make build
./build/wcam_app
```

The build target does not install packages. If a required dependency is missing,
it points to `make setup`. For a Debug build, run `make build BUILD_TYPE=Debug`.

## Make targets

Running `make` or `make help` lists the available targets; it does not run them.
Run a target explicitly to perform that action:

| Target | Description |
|---|---|
| `make setup` | Install Linux build/runtime dependencies and configure camera access. |
| `make attach-camera` | Attach a USB camera to WSL. Optionally select one with `BUSID=...`. |
| `make detach-camera` | Detach a USB camera from WSL. Optionally select one with `BUSID=...`. |
| `make build` | Configure and compile the app. |
| `make test` | Build the app and run the test suite. |
| `make test-interactive` | Build and run the camera/display interactive test. |
| `make clean` | Remove the build directory. |

## Command-line options

The app accepts these options:

```bash
./build/wcam_app --help
./build/wcam_app --input get
./build/wcam_app --input set 1
./build/wcam_app --resolution get
./build/wcam_app --resolution set 640x480
./build/wcam_app --flip-vertically --flip-horizontally --invert
./build/wcam_app --web
```

`--input get` lists video sources discovered by GStreamer. Use the 1-based
number from that list with `--input set` to start a preview; the displayed
`/dev/videoN` path, if available, is diagnostic information, not the selector.
With no options, the first discovered source is previewed. List order can
change when devices are connected or removed.

Use `--resolution get` to list the discrete capture sizes advertised by the
first camera. `--resolution set WIDTHxHEIGHT` starts a live preview at that
capture size if the selected camera's GStreamer capabilities allow it; both
lowercase `x` and uppercase `X` are accepted. You can combine it with
`--input set INDEX` to choose another listed source. The request is applied
through a capture caps filter. Without an explicit resolution, the app prefers
960x540, then 640x480, when the camera advertises either size. These are the
largest tested usable modes; 960x540 shows some gray lines, which the user
accepted, while 1280x720 produced a gray image on the validated camera. If
neither preferred size is advertised, the camera's default mode is left
unconstrained. Explicit and preferred sizes use JPEG when available, falling
back to raw video. The startup message reports the selected size or that the
camera default is being used. Press Ctrl+C to stop the preview.
The transform flags can be combined with each other, `--input set INDEX`, and
`--resolution set WIDTHxHEIGHT`. `--flip-horizontally` mirrors the image left
to right; `--flip-vertically` mirrors it top to bottom. `--invert` applies
Frei0r's color inversion filter. It converts frames to RGBA for that filter,
then converts them back to a sink-compatible format. The runtime dependencies
are installed by `make setup`; if inversion is unavailable, check for
`frei0r-filter-invert0r` with `gst-inspect-1.0`.

Pass `--web` to start a local web page and WebRTC signaling endpoint at
`http://localhost:8080/` or the next available port if 8080 is occupied. The
app prints the selected URL. Open it in a browser and select **Connect**; the
browser is not opened automatically. In this mode, the browser replaces the
native preview window, and the stream is sent only while its single supported
browser viewer is connected. The page provides controls for scale,
horizontal/vertical flip, and color inversion; the terminal shortcuts remain
available when the app is run interactively. The app itself hosts the HTTP
page and WebSocket signaling server; no separate web server is needed. The
page displays camera input FPS alongside browser-presented FPS. Input FPS
counts frames after camera decoding/conversion and before processing; browser
FPS counts frames presented by the video element. In local preview mode, an
overlay displays that input rate alongside buffers delivered to the display
sink. The sink rate is not a direct measurement of monitor scanout or unique
camera frames; the compositor can repeat the latest frame while producing
output buffers. These are approximate one-second rates, not a frame-rate
guarantee. The server listens on the local machine only. The user reports
WebRTC playback working on the current PC after updating the camera driver;
the reason for the earlier failure is unknown. Access from other devices or
networks has not been validated.

### How browser controls work

The browser sends button actions as JSON over the `/signal` WebSocket, which
also carries WebRTC signaling. For example, the invert button sends:

```json
{"type":"control","action":"invert"}
```

The app accepts control actions once the WebRTC connection is established.
Its WebSocket handler calls the same processing functions used by terminal
shortcuts to update the GStreamer transform elements. Video travels separately
over WebRTC. After a successful browser or terminal action, the app sends the
updated control state back over the WebSocket; errors from browser actions are
also reported to the page.

To manually verify that Chrome is receiving H.264 at 1080p, first start the app
with a camera that supports this capture mode:

```bash
./build/wcam_app --web --resolution set 1920x1080
```

Before connecting from the page, open `chrome://webrtc-internals` in Chrome.
Open the URL printed by the app in another tab and select **Connect**, then
return to `webrtc-internals`. In the active PeerConnection's video
`inbound-rtp` stats, check for `frameHeight=1080` and a codec entry such as
`[codec]=H264 (...)`. For example:

```text
Stats graphs for inbound-rtp (kind=video, ..., frameHeight=1080, ..., [codec]=H264 (...))
```

Increasing `bytesReceived` and `framesDecoded` graphs confirm that video data
is arriving and being decoded. A `decoderImplementation` value such as
`ExternalDecoder (D3D11VideoDecoder)` identifies Chrome's selected decoder.

When the app is connected to a terminal, you can also change the running
preview interactively:

| Key | Action |
|---|---|
| `+` / `-` | Multiply or divide the image scale by 1.1 per press around the center of the fixed preview area. Enlargement is cropped equally at the edges; reduction is centered with black borders. The camera capture mode stays unchanged, and the scale is limited to 25%-400% of the negotiated input size. |
| `h` | Toggle horizontal flip. |
| `v` | Toggle vertical flip. |
| `i` | Toggle color inversion. |
| `q` | Stop the preview. |
| `?` | Show controls. |

Keep the terminal focused while typing controls. `Ctrl+C` remains available.
If stdin is not a terminal, keyboard shortcuts are unavailable; in `--web`
mode, the browser controls remain available.
After the transforms, raw frames pass through `x264enc` and `h264parse`.
Without `--web`, `avdec_h264` decodes them back to raw frames for the native
screen sink. With `--web`, the encoded stream is packetized as RTP for WebRTC
and the local H.264 decoder and display sink are not started.

Remove compiled outputs with:

```bash
make clean
```

This removes the build directory, including its CMake cache, so the next build
configures from scratch.

Run the automated test suite with:

```bash
make test
```

`make test` builds the app first, then checks CLI behavior and runs a
camera/display-independent video-processing integration test. It is not a unit
test: it sends synthetic frames through the same GStreamer chain used by the
app and checks frames arriving at an appsink. It verifies the scaled image
is centered at the 352x264 geometry requested by `+` by comparing checkerboard
pixels, returns to the original size with `-`, and remains inside a fixed
320x240 preview area. It verifies black borders and inversion pixels, and
checks pixel-level horizontal and vertical flipping with inversion both off
and on. It also checks that the decoder receives negotiated H.264 caps and
that the encoder and decoder run on separate GStreamer queue threads.
The browser WebRTC path is validated manually; the automated suite does not
open a browser peer.

The `interactive_controls` shell test starts the real preview at 640x480 in a
pseudo terminal, sends the controls, and checks their console messages. It
verifies that zoom stops at 25% and 400%, tests inversion with no flips and
with each flip individually, and cycles through flip combinations at normal,
maximum, and reduced scale with inversion enabled and disabled. Before zoom
boundary checks, it toggles both active flips off. At each scale, it sends four
`v` and four `h` presses, returning to the starting orientation. Transform
keys are spaced 250 ms apart so changes are visible in the preview; zoom-limit
presses are sent 120 ms apart. It requires an accessible camera that advertises
640x480 and a graphical display; CTest skips it when these are unavailable.
Run just this suite with `make test-interactive`. It checks the periodic FPS
reports and the final full-run summary. These include average input and
display-sink FPS, buffer counts, and the signed difference (sink minus input).
The test fails if the required measurements are unavailable, but does not pass
or fail based on the FPS difference.

The sink counts delivered buffers, which may include frames repeated by the
compositor; the difference is not a count of lost frames or a measurement of
physical screen refresh. Every local preview prints a report approximately
every 10 seconds, covering the elapsed interval since the previous report.
On exit it reports the full-run average, including startup, and, if a periodic
report was printed, the final partial interval. No option is required. In
`--web` mode, the app reports the input average; browser output FPS is measured
in the browser and is not available to the app.

To try a real preview manually:

```bash
./build/wcam_app --input set 1 --resolution set 640x480 \
  --flip-horizontally --flip-vertically --invert
```

While the preview is running, press `+`, `-`, `h`, `v`, `i`, or `q` in the
focused terminal.

## Testing coverage

`make test` builds the app and runs these CTest cases:

The test sources and scripts are in [tests/](tests/); the checks and
environment-dependent skips are described above.

| Test | Coverage |
|---|---|
| `cli` | Command-line options and error handling. |
| `frame_rate` | FPS sampling, startup warm-up, and whole-run average calculations. |
| `video_processing` | Synthetic frames through the GStreamer processing chain, including pixel-level transform checks and H.264 negotiation. |
| `interactive_controls` | Controls in a live preview; requires an accessible 640x480 camera and graphical display, otherwise CTest skips it. |

The processing test uses synthetic frames, not a physical camera. The automated
suite does not connect a browser WebRTC peer. A work-laptop app run was
reported at 30 FPS camera input and 30 FPS output, demonstrating rate matching
in that setup. Broader performance across machines and output modes, and a
repeatable benchmark, remain to be recorded.

## Requirements coverage

| Requirement | Status |
|---|---|
| FR-01 Camera input | Implemented; preferred startup mode validated. |
| FR-02 Scale the video | Implemented; synthetic output and live controls tested. |
| FR-03 Invert colors | Implemented; synthetic output tested. |
| FR-04 Flip the image | Implemented; synthetic output and live controls tested. |
| FR-05 H.264 output | Implemented for local display and optional WebRTC. |
| FR-06 Screen output | Implemented; native live preview tested. |
| FR-07 Preserve frame rate | 30 FPS input and output reported on a work laptop; broader performance validation pending. |

FR-07 has no agreed numeric FPS or frame-drop acceptance threshold yet. Its
counters report measured rates; they do not guarantee frame-rate preservation.
See [Requirements and Interpretation](docs/REQUIREMENTS.md) for the detailed
requirement definitions, evidence, and remaining validation.
