BUILD_DIR ?= build
BUILD_TYPE ?= Release

.PHONY: setup attach-camera detach-camera build clean test test-interactive

setup:
	bash scripts/setup-linux.sh

attach-camera:
	bash scripts/attach-wsl-camera.sh

detach-camera:
	bash scripts/detach-wsl-camera.sh

build:
	@command -v cmake >/dev/null 2>&1 || { printf 'CMake is required. Run make setup.\n' >&2; exit 1; }
	@command -v pkg-config >/dev/null 2>&1 || { printf 'pkg-config is required. Run make setup.\n' >&2; exit 1; }
	@pkg-config --exists gstreamer-1.0 gstreamer-app-1.0 || { printf 'GStreamer development files are missing. Run make setup.\n' >&2; exit 1; }
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DBUILD_TESTING=ON
	cmake --build $(BUILD_DIR) --parallel

clean:
	@if [ -f "$(BUILD_DIR)/CMakeCache.txt" ]; then \
		cmake --build "$(BUILD_DIR)" --target clean; \
	else \
		printf 'No configured build at %s; nothing to clean.\n' "$(BUILD_DIR)"; \
	fi

test: build
	ctest --test-dir "$(BUILD_DIR)" --output-on-failure

test-interactive: build
	ctest --test-dir "$(BUILD_DIR)" --output-on-failure -R '^interactive_controls$$'
