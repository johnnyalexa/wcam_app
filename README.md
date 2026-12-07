# wcam_app

wcam_app is a C++17 real-time video processing application for Linux. It is
initially being developed and validated under WSL2 with a V4L2 camera.

## Planned functionality

The first release is intended to capture a live camera stream, scale it,
invert its colors, flip it, encode it as H.264, and display the processed
video while preserving the input frame rate as much as possible.

This initial project scaffold does not yet implement those features.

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
install packages or change group membership automatically.

## Building

Configure and build with:

```bash
make build
./build/wcam_app
```

The build target does not install packages. If a required dependency is missing,
it points to `make setup`. For a Debug build, run `make build BUILD_TYPE=Debug`.

## Command-line options

The prototype accepts these options:

```bash
./build/wcam_app --help
./build/wcam_app --input get
./build/wcam_app --input set 1
./build/wcam_app --resolution get
./build/wcam_app --resolution set 640x480
./build/wcam_app --flip-vertically --flip-horizontally --invert
```

`--input get` lists video sources discovered by GStreamer. Use the 1-based
number from that list with `--input set`; the displayed `/dev/videoN` path, if
available, is diagnostic information, not the selector. The first discovered
source will be the default when preview is implemented. List order can change
when devices are connected or removed.

Use `--resolution get` to list modes or `--resolution set WIDTHxHEIGHT` to
request one. Both lowercase `x` and uppercase `X` are accepted.
The simulated resolution list contains 320x240 and 640x480; it is not queried
from the camera. With no options, the app reports that it would start a normal
preview using the camera's default settings. These commands currently report
the intended actions only; they do not capture or process video.

Remove compiled outputs with:

```bash
make clean
```

This keeps the CMake configuration so the next build can reuse it.

Run the CLI integration tests with:

```bash
make test
```

`make test` builds the app first, then checks help output, simulated resolution
listing, a valid resolution request, uppercase `X`, and rejection of an
unsupported resolution.

## Current status

The repository currently contains the build scaffold and a CLI prototype that
reports intended actions. Camera capture and video processing are not
implemented yet.
