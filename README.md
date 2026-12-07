# wcam_app

wcam_app is a C++17 real-time video processing application for Linux. It is
initially being developed and validated under WSL2 with a V4L2 camera.

## Planned functionality

The first release is intended to capture a live camera stream, scale it,
invert its colors, flip it, encode it as H.264, and display the processed
video while preserving the input frame rate as much as possible.

The app currently discovers cameras, displays a live preview, and can request
a capture size supported by the selected camera. Horizontal and vertical
flips and color inversion can be applied to the live preview. Scaling and
H.264 output are still planned.

## Dependencies

- Ubuntu 20.04 or a compatible Linux distribution
- CMake 3.16 or newer
- A C++17 compiler such as GCC or Clang
- GStreamer 1.x development packages and runtime plugins
- pkg-config, Make, and V4L2 utilities

On Ubuntu or Debian, install the build and runtime dependencies with:

```bash
make setup
```

This explicitly runs `apt-get update` and installs the required packages with
administrator permission. It then offers an optional prompt to add the current
account to the `video` group for camera access. This grants access to video
devices and requires a new login session to take effect. The build will not
install packages or change group membership automatically. When run in WSL,
setup also offers to attach the Bison camera to WSL; accepting may display a
Windows administrator prompt if USBIPD-WIN needs to share the device.

## Reattach a camera to WSL

After restarting Windows, open an Ubuntu/WSL terminal and leave it running.
From the project directory in that terminal, run:

```bash
make attach-camera
```

The script finds the Bison Integrated Camera (`5986:212b`) and attaches it.
If it has not been shared with USBIPD-WIN yet, the script requests Windows
administrator approval to bind it first. If multiple matching cameras are
connected, it asks which one to use. To specify a device manually, pass
`-BusId 1-6` to the PowerShell script, using the current BUSID from
`usbipd list`:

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

## Command-line options

The app accepts these options:

```bash
./build/wcam_app --help
./build/wcam_app --input get
./build/wcam_app --input set 1
./build/wcam_app --resolution get
./build/wcam_app --resolution set 640x480
./build/wcam_app --flip-vertically --flip-horizontally --invert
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
through a capture caps filter. Without a resolution request, the camera's
default format and size are used. Requested modes prefer JPEG when available,
falling back to raw video. Press Ctrl+C to stop the preview.
The transform flags can be combined with each other, `--input set INDEX`, and
`--resolution set WIDTHxHEIGHT`. `--flip-horizontally` mirrors the image left
to right; `--flip-vertically` mirrors it top to bottom. `--invert` applies
Frei0r's color inversion filter. It converts frames to RGBA for that filter,
then converts them back to a sink-compatible format. The runtime dependencies
are installed by `make setup`; if inversion is unavailable, check for
`frei0r-filter-invert0r` with `gst-inspect-1.0`.

Scaling and H.264 output are not implemented yet.

Remove compiled outputs with:

```bash
make clean
```

This keeps the CMake configuration so the next build can reuse it.

Run the CLI integration tests with:

```bash
make test
```

`make test` builds the app first, then checks help output, camera-source
listing and invalid selections, capability-based resolution listing, transform
option parsing, and invalid dimensions. Starting a real preview requires a
connected camera and display, so verify the processing flags manually, for
example:

```bash
./build/wcam_app --input set 1 --resolution set 640x480 \
  --flip-horizontally --flip-vertically --invert
```

## Current status

The app can discover camera sources and display a live preview from the first
source or a selected index. It can query and request capture modes supported
by the selected camera. It can also invert colors and flip the preview
horizontally and/or vertically. Scaling and H.264 output are not implemented
yet.
