# Requirements and Interpretation

## Original email text

```text
[1]Input: video stream captured from camera (the one from your laptop should be enough; use its default video format)
Output: processed video stream displayed on a screen (using a screen as sink would allow us to preserve the performance; basically, we aim for sort of a real time transformation which preserves the frame rate of the input)
Processing: The application which is fed with the input above shall perform the following actions:
Force the format at the output to H264
Scale the video
Invert colors
Flip it
Deliverables (minimum): README (compiling instructions), build system (makefile, autotools, or whatever you prefer), sources (in any versioning tool you prefer, your GitHub would be great).
Misc: A compiled programming language shall be used and ideally Linux for the host OS.
```

**Status:** Camera input, scaling controls, inversion, flips, local H.264
display, and optional WebRTC browser output are implemented. Synthetic tests
cover transformed pixels and H.264 caps. The user reports that inversion works
but is slow on one laptop, and that WebRTC playback now works on the current
PC after a camera-driver update. A work-laptop app run was reported at 30 FPS
camera input and 30 FPS output, though the measurement details were not
recorded. Broader performance validation and a pass/fail threshold remain open.
**Source:** `plan.md` and the original project challenge
**Purpose:** Record each requirement, its interpretation, dependencies,
implementation status, and validation evidence.

**Current coverage:** Camera input, scaling, inversion, flipping, native
screen preview, and optional browser output have working implementations.
Synthetic integration tests check transform pixels, scale geometry, and
negotiated H.264 caps. The interactive test drives a real 640x480 camera
preview and checks control/status output, but does not capture rendered camera
pixels. The preview encodes transformed raw frames as H.264 and decodes them
for local display; WebRTC sends the encoded stream to the browser. Browser
playback is manually reported working on the current PC. A work-laptop run
was reported at 30 FPS input and output, but its output mode and measurement
interval were not recorded; a repeatable full-application benchmark remains
pending.

## Functional requirements

<details>
<summary>FR-01 — Camera input · Status: Implemented; preferred startup mode validated</summary>

**Original wording**

> Input: video stream captured from camera (the one from your laptop should be enough; use its default video format)

**Prerequisites**

- [x] If developing in WSL, make the Windows camera available inside WSL.

  Install USBIPD-WIN once from PowerShell:

  ```powershell
  winget install --interactive --exact dorssel.usbipd-win
  ```

  These `usbipd` commands run in **Windows PowerShell**, not in WSL. After
  installation, open a WSL terminal and leave it running. Then open a fresh
  **PowerShell as Administrator**, find the camera's `BUSID`, and enter it
  when prompted:

  ```powershell
  usbipd list
  $busid = Read-Host "Enter the camera BUSID"
  usbipd bind --busid $busid
  usbipd attach --wsl --busid $busid
  ```

  If `winget` is unavailable, install USBIPD-WIN using the instructions in
  [Microsoft's WSL USB guide](https://learn.microsoft.com/windows/wsl/connect-usb).

- [x] Install compatible camera and multimedia tools/libraries in WSL.

  For Ubuntu or Debian-based WSL distributions:

  ```bash
  sudo apt update
  ```

  Then install the packages with this single-line command:

  ```bash
  sudo apt install -y usbutils v4l-utils gstreamer1.0-tools gstreamer1.0-plugins-good gstreamer1.0-plugins-base gstreamer1.0-x libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev
  ```

- [x] Confirm the camera can be accessed with elevated privileges.

  Replace `/dev/video0` if the camera appears under a different device path:

  ```bash
  id
  ls -l /dev/video*
  sudo v4l2-ctl --device=/dev/video0 --all
  ```

  Elevated access was confirmed with `sudo`. Normal-user access is also
  confirmed: the live interactive preview test opens the camera without `sudo`.

**Manual validation**

- [x] Confirm the attached USB camera is visible in WSL.

  ```bash
  lsusb
  ```

- [x] Identify the camera capture node and distinguish it from the metadata node.

  ```bash
  sudo v4l2-ctl --device=/dev/video0 --all
  sudo v4l2-ctl --device=/dev/video1 --all
  ```

- [x] Inspect the camera's supported formats.

  Replace `/dev/video0` with the camera's capture device path:

  ```bash
  sudo v4l2-ctl --device=/dev/video0 --list-formats-ext
  ```

- [x] Read the camera's current active format and frame interval.

  Replace `/dev/video0` with the camera's capture device path. This reports the
  current active format and frame interval. On this PC, it reported
  1280x720 MJPEG at 30 FPS before explicit-size previews and 640x480 MJPEG at
  30 FPS afterward. UVC descriptors in the second environment separately
  reported firmware-declared defaults of 1280x720 at 30 FPS for MJPEG and
  1280x720 at 10 FPS for YUYV.

  ```bash
  sudo v4l2-ctl --device=/dev/video0 --get-fmt-video --get-parm
  ```

- [x] Open a camera stream and confirm live video works in WSL.

  This command was reported to work on the currently configured PC. Stop the
  stream with `Ctrl+C`.

  ```bash
  sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=320,height=240,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
  ```

  A second successful preview used 640x480:

  ```bash
  sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
  ```

  These tests explicitly request 320x240 and 640x480 MJPEG at 30 FPS. They
  verify preview and FPS display at both sizes, but do not test the camera's
  default mode or a fixed 15-second benchmark.

**Coding sub-requirements** *(after prerequisites and manual validation)*

- [x] Open a camera and receive its live video frames.
- [x] Use a camera-supported video format and prefer a validated capture size
  when available; otherwise let GStreamer negotiate the camera's default mode.
- [x] Report clearly if the camera cannot be found, opened, or read.

**Acceptance**

- [x] The application receives live frames using a supported capture mode;
  when neither validated preferred size is available, the camera's default
  capture mode remains unconstrained.

**Implementation:** Camera discovery and live preview are implemented. Without
`--resolution set`, the preview prefers 960x540 and then 640x480 when supported,
using JPEG when available. If neither size is advertised, the capture format
and size remain unconstrained and GStreamer negotiates the camera's default
mode. Camera discovery, pipeline setup, and runtime failures are reported to
the user.

**Validation evidence:** On the currently configured PC, USB passthrough is
confirmed. `/dev/video0` is a V4L2 video-capture node and `/dev/video1` is a
metadata-only node. Before running explicit-size previews, the active capture
mode was reported as 1280x720 MJPEG at 30 FPS. After the previews, a later
query reported 640x480 MJPEG at 30 FPS. The camera reports MJPEG and YUYV
capture modes. V4L2 inspection and permission checks use `sudo` on this PC.
Live video was displayed with the FPS overlay at 320x240 and 640x480 MJPEG,
both requested at 30 FPS. The live interactive test also opens the camera as
the normal user. The 960x540 MJPEG mode works at 30 FPS, though
the user noted some gray lines and chose to keep it as the default. In the
second environment, the firmware-declared 1280x720 MJPEG mode produced a gray
image, while tested YUYV modes produced corrupted or partially green images.
A separate user-provided test summary reports 30.15 FPS for direct V4L2
capture and 30.55 average FPS for GStreamer rendering at 320x240 MJPEG, with
no gaps or sink drops reported; the exact timed measurement window is not
recorded here. Normal-user access is validated by the live interactive preview
test, which opens the camera without elevated privileges.

**Updated startup decision:** Prefer 960x540, then 640x480, when the camera
advertises those validated sizes. The user accepts the gray lines seen at
960x540 and chose to keep it as the default. If neither size is available,
leave capture unconstrained and let GStreamer negotiate the camera's default
mode. Explicit `--resolution set WIDTHxHEIGHT` requests continue to override
this preference. Keep firmware-declared per-format defaults distinct from the
current V4L2 configuration.

</details>

<details>
<summary>FR-02 — Scale the video · Status: Implemented; synthetic output and live controls tested</summary>

**Original wording**

> Scale the video

**Interpretation**

Change the displayed image size without changing the camera's capture mode.
In the interactive preview, `+` multiplies the image scale by 1.1 and `-`
divides it by 1.1. The image is centered in a fixed-size preview area:
enlargement is cropped equally at the edges, and reduction is
centered with black borders. Aspect ratio is preserved to the nearest even
pixel dimensions, and image scale is bounded to 25%-400% of the negotiated
input dimensions.

**Manual validation**

- [x] Feed synthetic 320x240 video through the app's processing chain and
  verify `+` sets centered image geometry to 352x264 while the preview remains
  320x240, then `-` restores the original geometry.
- [x] Preserve aspect ratio, rounding output dimensions to the nearest even
  pixel sizes for common raw-video formats.
- [x] A camera-fed 320x240-to-640x480 GStreamer scaling preview was run; the
  verbose output showed 640x480 output caps. See `console_full.log`.

Interactive scaling changes the image size within a fixed preview area; it
does not change the camera capture mode or monitor resolution. The synthetic
test checks the compositor pad geometry and fixed output caps. The standalone
camera command below checks a separate GStreamer scaling pipeline, not the
app's live controls.

This command uses the camera's known working MJPEG 640x480@30 mode and scales
the actual camera video down to 320x240. The input resolution is 640x480 to
match the other transformation checks; the different output resolution
demonstrates scaling. The example output size is not yet an agreed requirement.
Replace `/dev/video0` or the input caps if needed for your camera. Stop the
preview with `Ctrl+C`.

```bash
sudo gst-launch-1.0 -v v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoscale ! video/x-raw,width=320,height=240 ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

In the verbose output, confirm the caps after `videoscale` report
`width=(int)320, height=(int)240`. This validates the GStreamer pipeline with
camera input, not wcam_app.

**Coding sub-requirements**

- [x] Apply scaling to each frame using GStreamer's compositor.
- [x] Make output dimensions adjustable interactively relative to the
  negotiated input dimensions.

**Acceptance**

- [x] The synthetic processing test verifies scale-up and scale-down image
  dimensions, centered compositor geometry, and black border pixels for the
  reduced image.
- [x] The live interactive test drives scaling to both limits and checks the
  reported sizes and bounds.
- [ ] Visually verify scaling and centering from captured camera pixels.

**Implementation:** The interactive preview uses a `compositor` pad to set
the image size and centered position while a capsfilter keeps the output
viewport at the negotiated input dimensions. `+`/`-` adjusts the compositor
geometry by multiplying or dividing the scale by 1.1 without changing camera
capture caps. Image scale is limited to 25%-400%; dimensions are rounded to
the nearest even pixel sizes.

**Validation evidence:** The `video_processing` CTest sends synthetic
320x240 frames through the same processing-chain builder used by the app. It
compares checkerboard pixels to verify the centered 352x264 scale-up crop,
checks centered black borders on scale-down, and confirms the displayed
viewport remains 320x240. The `interactive_controls` test runs the app with a
real 640x480 camera and drives the scale to 25% and 400%, checking the console
reports and bounds. It does not inspect captured preview pixels.

</details>

<details>
<summary>FR-03 — Invert colors · Status: Implemented; synthetic output tested</summary>

**Original wording**

> Invert colors

**Interpretation**

Apply Frei0r's per-channel color inversion to each video frame. The app
converts decoded frames to RGBA for the filter, then converts them back to a
sink-compatible format. Other input formats are supported when GStreamer can
convert them to RGBA.

**Manual validation**

- [x] Run the live app with `--invert`, toggle inversion off, and toggle it
  back on. The user reports that the image changes correctly, but inversion is
  noticeably slow on one laptop; response/render latency has not been measured.
- [ ] Use an input pattern or image with known colors and compare the output
  against the agreed inverted-color reference.
- [ ] Check the result with each pixel format that the application claims to
  support.

Compare the actual camera preview before and after inversion. These commands
use the known working MJPEG 640x480@30 mode; replace
`/dev/video0` or the input caps if needed. Stop each preview with `Ctrl+C`.

The inversion command requires GStreamer's Frei0r filter. Check availability
with `gst-inspect-1.0 frei0r-filter-invert0r`; if it is missing on Ubuntu or
Debian, install the packages with:

```bash
sudo apt install -y gstreamer1.0-plugins-bad frei0r-plugins
```

Baseline:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

Inverted:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! frei0r-filter-invert0r ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

The user ran both commands. Each reached the PLAYING state, then ended after
the `ximagesink` output window was closed and reported `Output window was
closed`. The user reported that they worked. This confirms the camera-fed
GStreamer pipelines ran. The effect was later confirmed visually in wcam_app,
but comparison against an agreed inversion reference remains outstanding.
Prefer stopping the preview with `Ctrl+C` in the terminal.

**Coding sub-requirements**

- [x] Apply color inversion to each frame using the selected implementation.
- [x] Define and document the color-space behavior and supported pixel formats.

**Acceptance**

- [x] The synthetic processing test verifies a white pixel becomes black
  while inversion is enabled and returns to white when disabled.
- [ ] Compare live camera color output against a reference and verify all
  claimed input formats.

**Implementation:** The preview pipeline converts to RGBA, applies
`frei0r-filter-invert0r`, and converts to a sink-compatible output format.
For interactive switching, an `input-selector` chooses between raw and
inverted branches. The selected pad changes before the valve is opened or
closed; one-buffer leaky queues reduce stale-frame delay without guaranteeing
real-time performance. `--invert` can be combined with flip, camera, and
resolution options.

**Validation evidence:** The GStreamer Frei0r inversion element was exercised
with actual camera input. The synthetic wcam_app processing test verifies that
a white input pixel becomes black when inversion is enabled and returns to
white when disabled, including repeated toggles. The live interactive test
drives controls during a real preview; the user has also confirmed the effect
visually in the app. It does not compare captured camera pixels against a
reference or establish acceptable latency.

</details>

<details>
<summary>FR-04 — Flip the image · Status: Implemented; synthetic output and live controls tested</summary>

**Original wording**

> Flip it

**Interpretation**

Support flipping each frame horizontally and vertically as separate
operations.

**Manual validation**

- [x] Compare a camera preview with the output after each flip direction
  separately. The user reports both flip commands worked.

Compare the actual camera preview with each flip direction separately. These
commands use the known working MJPEG 640x480@30 mode; replace `/dev/video0` or
the input caps if needed. Run each command separately and stop each preview
with `Ctrl+C`.

Baseline:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

Horizontal flip:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoflip method=horizontal-flip ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

Vertical flip:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoflip method=vertical-flip ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

**Coding sub-requirements**

- [x] Support horizontal flipping as an independently selectable operation.
- [x] Support vertical flipping as an independently selectable operation.

**Acceptance**

- [x] The synthetic processing test verifies both flip directions with
  inversion disabled and enabled.

**Implementation:** `--flip-horizontally` and `--flip-vertically` apply
independent flips through GStreamer's `videoflip` element. The options can be
combined; requesting both produces a 180-degree rotation.

**Validation evidence:** The user reports that the separate horizontal and
vertical GStreamer camera-preview commands worked. The synthetic processing
integration test checks output pixels for both flip directions with inversion
disabled and enabled. The live interactive test exercises flip combinations
with the camera and display active, checking the reported control states but
not comparing captured camera pixels.

</details>

<details>
<summary>FR-05 — H.264 output · Status: Implemented for local display and optional WebRTC stream</summary>

**Original wording**

> Force the format at the output to H264

**Interpretation**

Encode the processed video as H.264. By default, decode it to raw frames for
local screen display. With `--web`, send the H.264 stream to a browser over
WebRTC instead of starting the local display branch.

**Prerequisites**

- [x] Select an available H.264 encoder plugin and confirm it accepts the
  processed video format.
- [x] Use the encoded stream for local display by decoding it before the sink.
- [x] Offer an optional browser output without changing the default local
  display behavior.

**Manual validation**

- [x] Verify the decoder input negotiates `video/x-h264` in the synthetic
  processing test.
- [x] Decode the encoded output and confirm frames remain viewable at the
  appsink and in the live camera preview.
- [x] Verify transformed pixels after the encode/decode stages in the
  synthetic processing test.
- [x] A camera-fed pipeline with scaling, color inversion, horizontal flip,
  H.264 encode/decode, and screen output reached PLAYING. See
  `console_full.log`; H.264 caps were not captured in that run.

Check that the required GStreamer elements are installed:

```bash
gst-inspect-1.0 x264enc
gst-inspect-1.0 h264parse
gst-inspect-1.0 avdec_h264
```

On Ubuntu or Debian, install their packages if needed:

```bash
sudo apt install -y gstreamer1.0-plugins-ugly gstreamer1.0-plugins-bad gstreamer1.0-libav
```

This command uses the camera's known working MJPEG 640x480@30 mode, encodes
the decoded frames as H.264, decodes them again, and displays the result.
Replace `/dev/video0` or the input caps if needed; stop with `Ctrl+C`.

```bash
sudo gst-launch-1.0 -v v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! x264enc tune=zerolatency speed-preset=ultrafast bitrate=2000 ! h264parse ! avdec_h264 ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

In the verbose output, look for negotiated `video/x-h264` caps between the
encoder and decoder. This remains a useful standalone camera check; the
application's synthetic processing test also checks negotiated H.264 caps.

**Coding sub-requirements**

- [x] Encode the processed frames as H.264.
- [x] Report missing encoder/decoder elements and pipeline runtime errors.

**Acceptance**

- [x] The transformed video is encoded as H.264 between the encoder and
  decoder before being displayed.

**Implementation:** The processing chain uses `x264enc` and `h264parse` after
the raw-frame transforms. In default mode, `avdec_h264` decodes the stream for
the screen sink. In `--web` mode, the H.264 stream is packetized as RTP and
sent through `webrtcbin`; local H.264 decoding and display are omitted. The
encoder uses the `ultrafast` preset, zero-latency tuning, and a 2000 kbit/s
target.

**Validation evidence:** The synthetic processing test checks that the
decoder receives `video/x-h264`, that encoder and decoder run on distinct
queue threads, and that transformed frames remain viewable after decoding.
The live interactive camera test also exercises the codec path. The user
reports that WebRTC playback now works on the current PC after updating the
camera driver; the earlier failure's cause is unknown. A full application
frame-rate benchmark remains pending under FR-07.

</details>

<details>
<summary>FR-06 — Screen output · Status: Implemented; native live preview tested</summary>

**Original wording**

> Output: processed video stream displayed on a screen

**Interpretation**

Render the processed video locally through a native screen sink. “Sink” means
the pipeline's output consumer; it does not by itself mean file or network
output.

**Prerequisites**

- [x] A Linux display environment is available through WSLg.
- [x] A GStreamer X11 screen sink (`ximagesink`) is available.

**Manual validation**

- [x] A live camera preview with an FPS overlay was displayed using
  `ximagesink` at explicit MJPEG modes. See the FR-01 preview commands above.
- [x] Run the live wcam_app preview with scaling, inversion, and flipping
  controls active; the interactive test verifies control reports and clean
  shutdown, not rendered pixel contents.

To run a direct 640x480 camera-to-screen preview, stop it with `Ctrl+C`:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

**Coding sub-requirements** *(after prerequisites and manual validation)*

- [x] Render processed frames in a native window using a screen sink.
- [x] Handle display setup and runtime errors and close the sink cleanly.

**Acceptance**

- [x] The camera preview is displayed in a native window; the live interactive
  test starts and stops this preview.

**Implementation:** `run_video_preview()` links the selected camera source
through optional capture caps, decoding/conversion, the shared processing
chain, and a native video sink. It prefers `ximagesink` when `DISPLAY` is set,
uses `waylandsink` for Wayland-only sessions, and falls back to
`autovideosink`. Pipeline setup and runtime bus errors are reported, and the
pipeline is stopped when the user quits or interrupts the preview.

**Validation evidence:** Native preview through WSLg with `ximagesink` has
been exercised with a real camera. The interactive test runs the app with the
preview sink active while it changes scale, flips, and inversion, then quits
cleanly. The test verifies console status, not captured camera pixels; the
synthetic test checks transformed pixels after H.264 decode.

**First-release scope:** By default, display the camera video in a native
local window. The optional browser stream is an additional project feature,
enabled with `--web`; that mode replaces the native window and sends the
encoded stream directly to the browser.

</details>

<details>
<summary>FR-07 — Preserve frame rate · Status: 30 FPS input/output observed on work laptop; broader performance validation pending</summary>

**Original wording**

> using a screen as sink would allow us to preserve the performance; basically,
> we aim for sort of a real time transformation which preserves the frame rate
> of the input

**Interpretation**

Keep output FPS as close as practical to the measured input FPS while
preserving frame integrity. The screen sink is a proposed way to avoid extra
output work; it does not guarantee frame-rate preservation.

**Prerequisites**

- [x] Camera input modes and nominal rates have been inspected.
- [x] FPS display has been exercised during native preview.
- [x] A 15-second camera-to-screen benchmark command is documented below.
- [ ] Verify the new camera-input versus browser-presented FPS comparison
  during an active WebRTC stream.
- [ ] Verify the camera-input versus display-sink FPS overlay during a local
  preview.

**Manual validation**

- [x] A work-laptop `wcam_app` run was reported at 30 FPS camera input and
  30 FPS output. This was reported as rate matching in that setup; the exact
  output mode and measurement interval were not recorded, so it is not a
  repeatable benchmark.
- [x] In the second environment, MJPEG 320x240 direct capture was reported
  at 30.15 FPS, with 30/30 frames and no sequence gaps.
- [x] In that environment, GStreamer rendering at MJPEG 320x240 was reported
  at 30.55 average FPS, with 469 rendered frames, zero sink-reported drops,
  and confirmed visual integrity.
- [x] The console log records a camera-fed GStreamer scaling preview with
  360 rendered frames, zero reported drops, and 30.09 average FPS over about
  12.15 seconds. This was not the documented 15-second benchmark.
- [ ] Run the documented 15-second benchmark and record its results. The
  existing approximately 12.15-second scaling run is not this fixed-duration
  benchmark.
- [x] The 640x480 interactive test measured the full transformed and H.264
  local-display path over 21.43 seconds: 28.98 FPS input, 28.51 FPS at the
  sink, and a sink-minus-input difference of -0.47 FPS. This is one
  environment-dependent run, not an acceptance threshold or a drop count.

For a 15-second camera preview and FPS measurement, run this command and let
`timeout` stop it; do not close the preview window. Replace `/dev/video0` or
the input caps if needed:

```bash
sudo timeout --signal=INT 15s gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false fps-update-interval=1000
```

Record the `fpsdisplaysink` current/average FPS, rendered frames, and reported
drops. GNU `timeout` may return status 124 when it reaches the 15-second
limit; that status is expected for this timed run. This measures the
camera-to-screen preview, not the full transformed/H.264 application.

**Coding and validation sub-requirements**

- [x] Count camera frames delivered to processing after decode/conversion.
- [x] Compare the input rate with browser-presented FPS in WebRTC mode and
  display-sink input FPS in local mode.
- [x] Report interval and whole-run input and sink averages and their
  difference during the interactive test, without an FPS-difference threshold.
- [ ] Record dropped frames when the sink reports them.
- [ ] Validate the new rate readings in a manual run and record the results.

**Acceptance**

The challenge specifies no minimum FPS, maximum latency, or acceptable
frame-drop threshold. A numerical pass/fail threshold remains undecided;
measurements are validation evidence, not mandatory user-facing telemetry.

**Implementation:** A pad probe counts raw frames after camera decoding and
conversion, before transforms. In local mode, a video overlay compares this
input FPS with buffers delivered to the display sink. In WebRTC mode, the app
sends the input rate to the browser over the signaling WebSocket, where it is
shown beside the browser-presented FPS. Rates are approximately one-second
averages; sink-delivered frames are not a direct measurement of physical
monitor scanout or unique camera frames, since the compositor can repeat the
latest frame while producing output buffers. The feature measures rates but
does not enforce a target or guarantee frame-rate preservation.

Every preview reports input FPS about every 10 seconds, for the elapsed
interval since the previous report. On exit it reports the whole run,
including startup and all control changes; if a periodic report was printed,
it also reports the final partial interval. In local mode, each report divides
the sink buffer count by the same elapsed time and reports sink FPS minus
input FPS. Missing required measurements fail the interactive test; the
difference itself is informational. In WebRTC mode, browser output FPS is
measured in the browser and is not available to the app for these reports.

**Remaining validation:** Compare the live overlay readings during local and
WebRTC previews, and repeat the complete transformed/H.264 measurement across
different environments. The separate GStreamer pipeline measurements do not
establish the rate of the complete wcam_app path.

</details>

## H.264 output and screen relationship

The original challenge requires both H.264 output and screen display, but does
not specify how those relate. A screen sink consumes displayable video frames;
an H.264 encoder produces a compressed bitstream.

**Current implementation:** encode the transformed frames as H.264. By
default, decode them to raw frames for the local screen sink. With `--web`,
send the encoded stream as RTP over WebRTC instead; the native display decoder
and sink are not started.

```text
Camera
  -> Capture / decode as required
  -> Scale / invert / flip
  -> H.264 encode
  -> H.264 parse
  -> H.264 decode -> Convert -> Native screen sink (default)

With --web:
  -> RTP packetization -> WebRTC browser viewer
```

An optional RTP/WebRTC output exposes the stream to one connected browser when
started with `--web`. File recording and other output consumers remain outside
the current scope.

## Optional browser stream

The original challenge does not require browser output. As an additional
feature, `--web` starts an embedded HTTP page and WebSocket signaling endpoint
at `http://localhost:8080/` or the next available port and replaces the native
screen preview; the selected URL is printed, and no separate web server is
required. The viewer must connect explicitly; only one browser viewer is
supported, and media is sent only while a peer connection is established. The
page exposes scale, flip, and inversion controls, while terminal controls
remain available when the app is run interactively. It displays the app's
measured camera input FPS alongside the playback FPS counted from frames
presented by the browser. Neither measurement enforces a fixed stream rate.
The user reports WebRTC playback working on the current PC
after a camera-driver update; the cause of the earlier failure is unknown.
The FPS indicator has not been manually checked with a live stream. Access
from other devices or networks has not been validated.

The build requires GStreamer WebRTC/SDP development libraries, JSON-GLib,
libsoup 3 (preferred) or libsoup 2, and the GStreamer NICE runtime plugin.
`make setup` installs these dependencies.

## Original constraints and current project choices

**From the challenge**

- Use a compiled programming language; the challenge does not name one.
- Linux is preferred ("ideally"), rather than stated as an absolute
  requirement.

**Current project choices, not additional challenge requirements**

- C++17.
- CMake as the build system, with a Makefile front-end for common commands.
- GStreamer for the video pipeline.
- A command-line interface for configuring runs and test cases. The current
  prototype uses `--input get` and `--input set INDEX`, `--resolution get`
  and `--resolution set WIDTHxHEIGHT`,
  `--flip-vertically`, `--flip-horizontally`, `--invert`, and `--web`. Camera inputs
  are discovered through GStreamer; `--input set INDEX` starts a preview, and
  the first discovered source is used by default. `--resolution get` queries
  the first source's discrete capture sizes; `--resolution set` applies an
  exact capture size when supported by the selected camera.
  Camera discovery, preview, resolution selection, scaling, inversion, flips,
  the H.264 encode/decode display path, and optional `--web` browser stream are
  implemented. `--web` replaces the native screen sink and offers browser
  controls for scaling, flips, and inversion.
- An explicit `make setup` command for installing Linux dependencies;
  `make build` will not install packages automatically.

## Deliverables

| ID | Deliverable | Current interpretation | Dependencies |
|---|---|---|---|
| D-01 | Source code | Sources in the project repository; C++17 is the current language choice. | Compiled-language toolchain. |
| D-02 | Build system | CMake builds and tests the app; the Makefile provides `setup`, `build`, `clean`, and `test` commands. | CMake, Make, and a C++ compiler. |
| D-03 | README | Include compiling instructions. | Verified build instructions. |

## Dependency relationships

Processing depends on camera frames in formats the chosen elements can handle.
H.264 output needs a compatible encoder, and screen output needs a working
display sink.

Frame-rate validation measures the end-to-end camera-to-screen path, not just
the camera's nominal frame rate.

These are logical dependencies; default local display encodes then decodes
the transformed video, while `--web` provides an RTP/WebRTC browser consumer.

## Open questions for review

1. What output dimensions should scaling use, or should they be configurable?
2. What exact output should color inversion produce, and which pixel formats
   must be supported?
3. Is a measurable frame-rate threshold expected? The challenge does not
   specify one.

## First-release scope

Build a simple compiled C++ command-line application for Linux that captures
the camera video and displays it in a native window. It will support a normal
preview and the required scaling, color inversion, horizontal flip, and
vertical flip, with run options supplied through the CLI. The required H.264
encoding remains in scope and is implemented as an encode/decode path before
local display. The optional local browser output is an additional feature,
not part of the original challenge.

## Deferred beyond the first release

- Camera controls and streaming to remote devices or networks.
- File recording.
- A repeatable full-application benchmark.
