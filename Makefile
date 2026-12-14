.DEFAULT_GOAL := help

BUILD_DIR ?= build
BUILD_TYPE ?= Release

ifneq ($(strip $(BUSID)),)
export CAMERA_BUSID := $(BUSID)
endif

.PHONY: help setup attach-camera detach-camera build clean test test-interactive

help:
	@printf '%s\n' \
		'Available targets:' \
		'  setup            Install Linux build/runtime dependencies and configure camera access.' \
		'  attach-camera    Attach a USB camera to WSL.' \
		'  detach-camera    Detach a USB camera from WSL.' \
		'  build            Configure and compile the app.' \
		'  test             Build the app and run the test suite.' \
		'  test-interactive Build and run the camera/display interactive test.' \
		'  clean            Remove the build directory.' \
		'  help             Show this target list.' \
		'' \
		'Examples: make build, make test, make attach-camera BUSID=3-2'

setup:
	bash scripts/setup-linux.sh

attach-camera:
	bash scripts/attach-wsl-camera.sh

detach-camera:
	bash scripts/detach-wsl-camera.sh

build:
	@command -v cmake >/dev/null 2>&1 || { printf 'CMake is required. Run make setup.\n' >&2; exit 1; }
	@command -v pkg-config >/dev/null 2>&1 || { printf 'pkg-config is required. Run make setup.\n' >&2; exit 1; }
	@pkg-config --exists gstreamer-1.0 gstreamer-webrtc-1.0 gstreamer-sdp-1.0 gstreamer-app-1.0 json-glib-1.0 || { printf 'GStreamer or JSON-GLib development files are missing. Run make setup.\n' >&2; exit 1; }
	@pkg-config --exists libsoup-3.0 || pkg-config --exists libsoup-2.4 || { printf 'libsoup development files are missing. Run make setup.\n' >&2; exit 1; }
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DBUILD_TESTING=ON
	cmake --build $(BUILD_DIR) --parallel

clean:
	@project_dir=$$(pwd -P); \
	build_dir=$$(realpath -m -- "$(BUILD_DIR)"); \
	case "$$build_dir" in \
		"$$project_dir"/*) ;; \
		*) printf 'Refusing to clean build directory outside the project: %s\n' "$(BUILD_DIR)" >&2; exit 1 ;; \
	esac; \
	if [ -d "$$build_dir" ]; then \
		cmake -E remove_directory "$$build_dir"; \
		printf 'Removed build directory %s.\n' "$(BUILD_DIR)"; \
	else \
		printf 'No build directory at %s; nothing to clean.\n' "$(BUILD_DIR)"; \
	fi

test: build
	cd "$(BUILD_DIR)" && ctest --output-on-failure --verbose

test-interactive: build
	cd "$(BUILD_DIR)" && ctest --output-on-failure --verbose -R '^interactive_controls$$'
