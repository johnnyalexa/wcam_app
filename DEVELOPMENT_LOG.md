# Development Log

## Previously validated environment

The following environment was validated on a different PC. It must not be
assumed to describe the PC currently being configured.

- Ubuntu 20.04 under WSL2
- WSL version: 3.0.5.0
- Linux kernel: 6.18.58.1-microsoft-standard-WSL2
- WSLg: 1.0.79
- USBIPD-WIN: 5.3.0
- Logitech HD Pro Webcam C920
- Camera USB VID:PID: 046d:082d
- V4L2 capture device: `/dev/video0`
- V4L2 metadata device: `/dev/video1`

The initially observed camera configuration was YUYV 4:2:2 at 640x480 and
approximately 30 FPS. The camera also supports native MJPEG and H.264
capture formats.

GStreamer native video rendering through WSLg has been validated, and a
GStreamer proof-of-concept pipeline covering the required transformations
has been executed successfully.

## Known limitation observed on the previously validated PC

USB/IP introduced significant camera capture performance limitations in that
WSL environment. Whether the same limitation applies on the PC currently
being configured is not yet known. The application should support both
physical camera capture and a synthetic video source for independent
performance testing.

No benchmark results are recorded here because no benchmark suite or
repeatable benchmark run has been completed by this project yet.

## Setup trace

### 2026-12-07 — Camera passthrough on a different PC

**Command run in PowerShell**

```powershell
usbipd list
```

**Observed result:** PowerShell reported that `usbipd` is not recognized as a
cmdlet or executable (`CommandNotFoundException`). USBIPD-WIN may be missing
on this PC or unavailable on the current `PATH`; this has not yet been
distinguished.

**Suggested next step at that point:** Install USBIPD-WIN with
`winget install --interactive --exact dorssel.usbipd-win`, open a fresh
PowerShell window, then retry `usbipd list`. The install attempt and follow-up
are recorded below.

**Automation note:** A future setup script should detect whether USBIPD-WIN is
installed and guide or perform its installation. USB device selection and
binding require the machine-specific BUSID and administrator privileges, so
the script must not assume those steps have already succeeded.

### 2026-12-07 — USBIPD-WIN installation

**Command run in PowerShell**

```powershell
winget install --interactive --exact dorssel.usbipd-win
```

**Observed result:** Winget accepted the Microsoft Store source agreements,
downloaded USBIPD-WIN 5.3.0, verified the installer hash, and reported
`Successfully installed`.

**Follow-up command run in the same PowerShell session**

```powershell
usbipd list
```

**Observed result:** PowerShell still reported `usbipd` as unrecognized. A
fresh PowerShell session had not yet been tried at this point; the current
session may not have picked up the PATH change made by the installer.

**Next step at that point:** Open a new PowerShell window and run
`usbipd list` again. The result is recorded below.

### 2026-12-07 — Camera detected by USBIPD-WIN

**Command run in a fresh PowerShell session**

```powershell
usbipd list
```

**Observed result:** The command succeeded. USBIPD-WIN listed an `Integrated
Camera` (`VID:PID 5986:212b`) at `BUSID 1-6`, with state `Not shared`.

**Status at this point:** The camera was detected by Windows but had not yet
been shared with or attached to WSL.

**Next step:** Bind `BUSID 1-6` from an elevated PowerShell session, then
attach it to WSL. This was attempted in the following entry.

### 2026-12-07 — Camera bind/attach and WSL-side check

**Commands run in Windows PowerShell**

```powershell
usbipd bind --busid 1-6
usbipd attach --wsl --busid 1-6
```

`usbipd list` showed the camera as `Shared` before the attach command. The
attach command reported that it selected the Ubuntu distribution, loaded
`vhci_hcd`, and detected the WSL NAT networking mode. No error was shown, but
the camera's visibility inside Linux has not yet been confirmed.

**Commands then mistakenly run inside WSL**

```bash
usbipd attach --wsl --busid 1-6
usbipd list
```

The WSL shell did not have the Windows `usbipd` command. It suggested
`linux-tools-common`, which is not the USBIPD-WIN utility used to attach
Windows USB devices to WSL.

**Package installed in WSL following that suggestion**

```bash
sudo apt install linux-tools-common
```

APT installed `linux-tools-common` and dependencies. A later `usbipd list`
inside WSL produced a warning that a `usbipd` tool for the running WSL kernel
was not found. The package installation also emitted
`ldconfig: /usr/lib/wsl/lib/libcuda.so.1 is not a symbolic link`.

**Status at the time:** The Windows-side bind succeeded; attach was attempted
without a reported error; Linux-side camera detection was still pending. The
extra Linux kernel tools are not needed for USBIPD-WIN camera attachment.

**Next step at the time:** Install the documented WSL camera packages, including
`usbutils` and `v4l-utils`, then run `lsusb` and `v4l2-ctl --list-devices`
inside WSL. Do not run Windows `usbipd` commands in the WSL shell. The USB
visibility check was completed in a later entry.

### 2026-12-07 — USB camera visible inside WSL

**Initial command typo**

```bash
sudo apt install usbutil
```

APT reported `Unable to locate package usbutil`.

**Correct package installed**

```bash
sudo apt install usbutils
```

APT successfully installed `usbutils` and `libusb-1.0-0`. Package setup
printed the same WSL CUDA linker warning:
`ldconfig: /usr/lib/wsl/lib/libcuda.so.1 is not a symbolic link`.

**Validation command**

```bash
lsusb
```

**Observed result:** WSL listed `5986:212b Bison Electronics Inc. Integrated
Camera`. This confirms USB passthrough to WSL. It does not yet confirm that
the V4L2 capture device is available.

**Next step at the time:** Install `v4l-utils` and run V4L2 queries to check
whether Linux exposes the camera as a video-capture device. Results are
recorded below.

### 2026-12-07 — V4L2 camera and metadata nodes identified

**User-reported setup notes:** The user reports needing to run `apt-get
upgrade` as well. When pasting multi-line shell commands, some lines did not
run, so package installation may need to be repeated. The exact upgrade
command, output, and which install commands were skipped were not provided.

**V4L2 commands run in WSL**

```bash
sudo v4l2-ctl --device=/dev/video0 --all
sudo v4l2-ctl --device=/dev/video1 --all
```

Both commands succeeded.

**Observed results:**

- `/dev/video0` is the camera's V4L2 video-capture node (`uvcvideo`).
- Its current active format is 1280x720 MJPEG at 30 FPS.
- `/dev/video1` is a metadata-capture node (`UVCH`), not a video-frame node.
- `v4l2-ctl --all` was run with `sudo`; non-root access has not been tested.
- Supported formats had not yet been enumerated at the time of this entry;
  that check is recorded below. A live video stream has not yet been tested.

**Documentation adjustment:** Package installation instructions now put
`apt update` and `apt install` in separate blocks, with the install command on
one line, to avoid the reported multi-line paste issue.

**Next steps at that time:** Enumerate supported formats for `/dev/video0`
(completed below), test camera access without `sudo`, and verify live video
with the GStreamer preview command once the required GStreamer packages are
installed.

### 2026-12-07 — Supported camera formats enumerated

**Commands run in WSL**

```bash
sudo v4l2-ctl --device=/dev/video0 --list-formats-ext
sudo v4l2-ctl --device=/dev/video0 --all
```

The second command repeated the active-format query already recorded above;
it again reported 1280x720 MJPEG at 30 FPS. Both commands were run with
`sudo`, so regular-user access remains unverified.

**Observed supported capture modes:**

- MJPEG: 1280x720, 320x180, 320x240, 352x288, 424x240, 640x360, 640x480,
  848x480, and 960x540, all at 30 FPS.
- YUYV: 1280x720 at 10 FPS; 320x180, 320x240, 352x288, 424x240, and 640x360
  at 30 FPS; 848x480 at 20 FPS; and 960x540 at 15 FPS.

**Current status:** Supported formats and the current active mode are
identified. Whether the current active mode is the intended interpretation
of “default,” regular-user access, and live video capture remain to be
validated.

### 2026-12-07 — Use elevated V4L2 inspection commands

**User direction:** Update the requirement's manual commands to use `sudo`,
since camera inspection commands succeeded with `sudo`.

**Documentation update:** V4L2 inspection and permission-check commands in
`docs/REQUIREMENTS.md` now use `sudo`. The permission check is recorded as
elevated access only; normal-user access remains unverified. The live-preview
command was shown with `sudo` for a future test. It had not yet been run at
the time of this entry; the successful preview test is recorded below.

### 2026-12-07 — Historical camera-test command not recorded

The earlier environment notes state that native GStreamer rendering through
WSLg and a proof-of-concept video pipeline were validated, but they do not
record the command, arguments, or observed output. A search of the current
workspace and available session history did not recover the earlier command.

The `sudo gst-launch-1.0 ... autovideosink` command previously listed in
`docs/REQUIREMENTS.md` was an untested suggestion, not a recovered historical
command. It has since been replaced by the user-reported working command
recorded below.

### 2026-12-07 — Suggested WSL development packages

**Source:** A package-install suggestion from GPT, provided by the user.

**Suggested command (not yet run or verified):**

```bash
sudo apt install -y \
    build-essential cmake pkg-config \
    libgstreamer1.0-dev \
    libgstreamer-plugins-base1.0-dev \
    gstreamer1.0-tools \
    gstreamer1.0-plugins-base \
    gstreamer1.0-plugins-good \
    gstreamer1.0-plugins-bad \
    gstreamer1.0-plugins-ugly \
    gstreamer1.0-libav \
    gstreamer1.0-x \
    frei0r-plugins \
    v4l-utils
```

The user previously reported that pasting multi-line commands did not always
execute every line. This suggested command has not yet been checked for that
shell behavior, and none of these additional packages are recorded as
installed by this suggestion.

### 2026-12-07 — Working camera preview with FPS display

**Command run in WSL (reported successful by the user):**

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=320,height=240,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

**Observed result:** The user reported that the command worked. It explicitly
requested 320x240 MJPEG at 30 FPS, decoded and converted the video, displayed
it through `ximagesink`, and enabled the FPS overlay. No numeric FPS result
or run duration was provided.

**Second command reported successful:**

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=640,height=480,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

This also requested MJPEG at 30 FPS and displayed the FPS overlay, at 640x480.
No numeric FPS result or run duration was provided.

**Scope:** These commands confirm working previews at the requested 320x240
and 640x480 modes. They do not validate the camera's default mode or a timed
15-second FPS test.

### 2026-12-07 — Current capture mode after preview tests

**Command run in WSL**

```bash
sudo v4l2-ctl --device=/dev/video0 --get-fmt-video --get-parm
```

**Observed result:** The current capture mode was 640x480 MJPEG at 30 FPS.
This differs from the earlier 1280x720 MJPEG at 30 FPS observation, which was
made before the previews explicitly requested 320x240 and 640x480. The new
reading is consistent with the explicit 640x480 request affecting the current
mode, but a fresh attach/reopen baseline has not been measured.

**Conclusion:** `VIDIOC_G_FMT`/`v4l2-ctl --get-fmt-video` reports the current
mode; it does not establish a universal immutable camera default. Which mode
the app should use on a fresh open, and how explicit CLI overrides should
work, remain open requirements questions.

### 2026-12-07 — Proposed CLI configuration

**Source:** A CLI design suggestion from GPT, provided by the user. This is a
proposal for review, not an approved requirement or implemented interface.

**Suggested examples (not run):**

```bash
./wcam_app --input-format auto
./wcam_app --input-format mjpeg --width 320 --height 240
./wcam_app --input-format h264 --width 640 --height 480
```

The current PC's camera advertises MJPEG and YUYV capture modes, but not H.264.
The `h264` example therefore has not been validated on this device. The
meaning of `auto`, whether width/height override the camera's default mode,
and behavior when a requested mode is unsupported remain open design
questions.

## Second development environment — 2026-12-07

The following results were provided by the user as a summary of tests with GPT.
They have not been independently reproduced in this session.

### Environment

- Host: `DESKTOP-4DLAADM`, Intel Core i7 laptop
- Distribution: Ubuntu 26.04.1 LTS under WSL2
- Kernel: `6.18.58.1-microsoft-standard-WSL2`
- GStreamer: 1.28.2
- Camera: Bison Electronics Integrated Camera (`5986:212b`)
- USB connection: High-Speed USB 2.0 (480 Mbps)
- Driver: `uvcvideo`
- Capture device: `/dev/video0`

### Camera modes and defaults

The camera supports MJPEG and YUYV capture; native H.264 capture is not
supported. A V4L2 query reported the current configuration as MJPEG,
640x480 at 30 FPS:

```bash
sudo v4l2-ctl -d /dev/video0 --get-fmt-video --get-parm
```

USB UVC descriptors were reported to declare these per-format defaults:

- MJPEG: 1280x720 at 30 FPS
- YUYV: 1280x720 at 10 FPS

The firmware-declared per-format defaults are distinct from the current V4L2
configuration; the application must not treat them as interchangeable.

### Capture and rendering validation

| Format | Resolution | Configured FPS | Result |
|---|---:|---:|---|
| MJPEG | 320x240 | 30 | PASS |
| MJPEG | 640x360 | 30 | PASS |
| MJPEG | 640x480 | 30 | PASS |
| MJPEG | 960x540 | 30 | PASS |
| MJPEG | 1280x720 | 30 | FAIL — gray image |
| YUYV | 320x240 | 30 | FAIL — partially green image |
| YUYV | 640x480 | 30 | FAIL — corrupted image |
| YUYV | 1280x720 | 10 | FAIL — corrupted image |

### Performance results

For MJPEG at 320x240:

- Direct V4L2 capture: 30.15 FPS.
- Captured frames: 30/30, with no sequence gaps.
- GStreamer native rendering: 30.55 average FPS.
- Rendered frames: 469.
- Video sink reported zero dropped frames.
- Visual integrity was confirmed.

Exact FPS measurements for the other successful MJPEG resolutions were not
recorded.

### Validated preview command

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=960,height=540,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

Native video rendering through WSLg was reported functional.

### Issues and observations

- FFmpeg reported corrupted V4L2 buffers.
- YUYV capture produced partially green or corrupted images at the tested
  resolutions.
- MJPEG at 1280x720 produced gray images despite reporting approximately
  30 FPS.
- USB/IP transport was suspected as a cause, but the root cause was not
  established.
- Kernel URB status `-104` was observed alongside unlink operations; its
  relationship to normal stream termination was not established.
- Reported rendering FPS does not by itself guarantee frame integrity.

### Implementation implications from the test summary

- Do not hardcode camera format, resolution, or frame rate.
- Query current capture configuration through `VIDIOC_G_FMT` and
  `VIDIOC_G_PARM`.
- Support YUYV, MJPEG, and H.264 input where the device provides them.
- Allow explicit capture configuration overrides.
- Detect and report corrupted or incomplete frames.
- Distinguish captured, processed, corrupted, dropped, and rendered frames.
- Support a synthetic source for independent performance benchmarking.
- Keep native display as the primary deliverable; web streaming remains
  optional future work.

### Next steps from the test summary

- Validate the complete transformation and H.264 encoding pipeline on the
  i7 laptop.
- Continue C++ implementation.
- Document WSL-specific camera limitations in the README.
- Include the required GStreamer packages in the Linux setup script.

### 2026-12-07 — Camera preview with Frei0r color inversion

The user ran the baseline camera preview and the same preview with
`frei0r-filter-invert0r`, both using the known working MJPEG 320x240@30 mode:

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=320,height=240,framerate=30/1 ! jpegdec ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

```bash
sudo gst-launch-1.0 v4l2src device=/dev/video0 ! image/jpeg,width=320,height=240,framerate=30/1 ! jpegdec ! videoconvert ! frei0r-filter-invert0r ! videoconvert ! fpsdisplaysink video-sink=ximagesink text-overlay=true sync=false
```

Both pipelines reached `PLAYING`. The baseline pipeline ran for about 6.37
seconds and the inversion pipeline for about 3.20 seconds before GStreamer
reported `Output window was closed` from `ximagesink` and stopped. The user
reported both commands worked. This confirms the camera-fed preview pipelines
ran with and without the Frei0r element; visual correctness against a known
inversion reference and use within wcam_app have not been established. To stop
future previews, use `Ctrl+C` in the terminal rather than closing the output
window.

### 2026-12-07 — Transformation test preferences clarified

The user requested consistent 640x480 camera input for the manual
transformation checks and clarified that horizontal and vertical flipping
should be tested as separate operations. The scaling example now uses 640x480
camera input and 320x240 output to demonstrate a dimension change; 320x240 is
an example, not an approved target dimension.

The user subsequently reported that both the separate horizontal and vertical
camera-flip commands worked.

### 2026-12-07 — Additional pipeline evidence from console log

The user supplied `console_full.log` as a record of the terminal work. It
contains these additional results:

- A camera-fed GStreamer pipeline scaled MJPEG 320x240 input to 640x480
  output. Verbose caps showed 640x480 at the scaler output. The FPS display
  reached 360 rendered frames, zero reported drops, and 30.09 average FPS
  before the preview window closed after about 12.15 seconds.
- A camera-fed pipeline at MJPEG 960x540 scaled to 480x270, applied Frei0r
  color inversion and a horizontal flip, then encoded with `x264enc`, parsed
  and decoded H.264, and displayed through `ximagesink`. It reached `PLAYING`
  and stopped after the output window closed at about 6.00 seconds. A repeat
  reached `PLAYING` and stopped after about 5.75 seconds. One repeat also
  reported a V4L2 internal stream error (`reason error (-5)`); its relation
  to the output-window closure is not established. The log does not capture
  negotiated H.264 caps or confirm visual correctness.
- The log also contains separate 640x480 horizontal- and vertical-flip
  camera commands; the user reports both worked.

These are GStreamer pipeline tests, not wcam_app validation. The 12.15-second
measurement is not the documented fixed 15-second benchmark.

### 2026-12-07 — Simplified non-functional requirements

The user chose to keep only the original challenge constraints in the
requirements list and record C++17, CMake, and GStreamer separately as current
project choices. Additional engineering requirements, such as a synthetic
benchmark source, per-stage telemetry, and explicit buffer-allocation goals,
are deferred unless later implementation or testing shows they are needed.

The user also chose a command-line application interface so tests can launch
the compiled program with case-specific arguments. Exact option names,
defaults, and supported overrides remain undecided.

The user clarified that the first release is a simple CLI-configured app that
displays the camera feed in a native window with the required transformations.
Browser-based delivery is deferred to a later release; the H.264/display
relationship remains an open architecture question.

The user wants a CMake build with a Makefile front-end for setup, build, and
test commands, including a separate inversion test. Dependency installation
will be explicit through `make setup`; `make build` will only build and report
missing packages. The `make setup` target is now implemented; `make build`,
`make test`, and `make inverted-test` were still future work at that point.

### 2026-12-07 — Added explicit dependency setup target

Added a top-level Makefile with `make setup`, calling
`scripts/setup-linux.sh`. The script installs the build tools and GStreamer
development/runtime packages using `apt-get`, after the user explicitly runs
the target. The build target does not install packages. `make build`,
`make test`, and `make inverted-test` remain future work.

### 2026-12-07 — Added Make build target

Added `make build` to configure and compile the app through CMake. It reports
missing CMake, pkg-config, or GStreamer development files and points to
`make setup`; it does not install packages. `BUILD_DIR` and `BUILD_TYPE` can
be overridden when invoking Make. The test targets remain future work.

### 2026-12-07 — Added Make clean target

Added `make clean` to remove compiled outputs through CMake while preserving
the configured build directory. It reports when there is no configured build
to clean.

### 2026-12-07 — Added CLI action-reporting prototype

Added help, simulated resolution get/set, vertical and horizontal flip, and
color inversion options. With no options, the app reports the intended normal
preview using the camera's default settings. The CLI reports actions only;
camera capture and video processing are not implemented.

Resolution commands require a `get` or `set` subcommand. Both uppercase `X`
and lowercase `x` are accepted in a resolution value.

### 2026-12-07 — Added CLI integration tests

Added a CTest integration test for help, simulated resolution listing, valid
resolution requests, uppercase `X`, and rejection of unsupported modes.
`make test` builds the app before running the checks; no pytest dependency is
needed.

### 2026-12-07 — Added camera source discovery

Added `--input get` to list GStreamer-discovered video sources and
`--input set INDEX` to report a requested 1-based entry. When preview is
implemented, the first discovered source will be the default. Device paths are
displayed only as diagnostic details; the list index is the CLI selector.

### 2026-12-07 — Implemented basic live preview

The no-argument run now previews the first discovered camera, and
`--input set INDEX` previews the selected source. The pipeline uses the
GStreamer device source, `decodebin`, `videoconvert`, and a display sink
without forcing capture caps. X11 is preferred on WSLg to avoid OpenGL/Zink
driver initialization errors. Scaling, color inversion, flips, resolution
changes, and H.264 output remain future work.

### 2026-12-07 — Added camera capture resolution selection

`--resolution get` now queries the first `GstDevice`'s caps, and
`--resolution set WIDTHxHEIGHT` applies a supported capture size with a
`capsfilter` before decoding. The get operation lists discrete sizes
advertised in raw-video and JPEG caps; set checks the requested exact size
against the selected device's capabilities and prefers MJPEG when available.
Resolution selection changes the camera capture mode; it is not display
scaling. The captured camera log lists multiple sizes in both YUYV and MJPEG
formats, while visual verification of the app's requested-mode preview still
requires the user's camera and display.

### 2026-12-08 — Preferred validated camera startup size

The user confirmed that 960x540 works in the live preview, with some gray
lines, and chose to keep it as the default. Startup now prefers 960x540, then
640x480 if the selected camera advertises it. If neither size is supported,
the camera's default capture mode remains unconstrained. Explicit
`--resolution set WIDTHxHEIGHT` continues to override the preference. The
interactive camera test checks that startup reports the selected size.

### 2026-12-07 — Implemented live-preview color inversion and flips

The preview CLI now applies `--invert`, `--flip-horizontally`, and
`--flip-vertically`, including combinations with camera and resolution
selection. GStreamer uses `videoflip` for flips and converts to RGBA around
`frei0r-filter-invert0r` for inversion. README, architecture, and requirements
documentation now describe the implemented behavior. `make test` passes;
visual verification through the app still requires a camera and display.

### 2026-12-08 — Added interactive frame scaling and preview controls

The processing chain uses a compositor pad to resize and position the image
inside a fixed-size viewport. In a terminal preview, `+` and `-` adjust image
scale in reciprocal 10% steps while leaving camera capture unchanged.
Enlargement is cropped symmetrically; reduction is centered with black
borders. Aspect ratio is maintained to the nearest even pixel dimensions, with
image scale limited to 25%-400% of the negotiated input size. Terminal keys
`h`, `v`, and `i` toggle the existing transforms; `q` stops preview and `?`
prints the controls. The app restores terminal settings on exit.

Added a synthetic appsink test using the same processing-chain builder as the
app. Checkerboard pixels verify the centered crop on zoom-in; white pixels
verify centered black borders on zoom-out while the displayed viewport stays
320x240. The test also verifies color inversion changes white to black and
back. Runtime inversion waits for RGBA caps negotiation before switching
branches, avoiding the filter's unknown-format error. `make test` covers these
functional checks and the existing CLI checks. Validation with a physical
camera remains pending.

### 2026-12-08 — Documented browser FPS and embedded web server

The `--web` page now counts frames presented by its video element and displays
a rolling browser playback FPS estimate. This is not a camera capture
measurement and does not enforce a fixed frame rate. The app itself hosts the
HTTP page and WebSocket signaling endpoint at `http://localhost:8080/`; a
separate web server is not required. The stream and controls were previously
verified manually in a local browser, but the new FPS display still needs
live verification. The automated test suite does not exercise the browser
page.
