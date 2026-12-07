# Architecture

The plan is to run `wcam_app` as a small C++ command-line program in Ubuntu
under WSL2. The webcam stays connected to Windows; PowerShell and USBIPD-WIN
share it with WSL, where Linux exposes it as a V4L2 camera device. The app
will use GStreamer to read and display the video.

The same executable can be started with different arguments for normal
preview, scaling, color inversion, or horizontal and vertical flip tests.
The exact option names and defaults are still to be decided.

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
Today, `main.cpp` only initializes GStreamer and prints its version.

## Building and testing

CMake will do the actual build. A small top-level Makefile provides
shortcuts for the common workflow:

- `make setup` explicitly installs the required Linux packages. It requests
  administrator permission and is never run automatically by a build.
- `make build` configures and builds the app. It checks for CMake, pkg-config,
  and GStreamer development files, and points to `make setup` if any are missing.
- `make clean` removes compiled outputs but keeps the CMake configuration.
- `make test` and `make inverted-test` are planned for when tests are added.

The `setup`, `build`, and `clean` targets are implemented. The test targets
and test suite have not been implemented.
