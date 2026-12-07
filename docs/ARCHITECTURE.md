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
