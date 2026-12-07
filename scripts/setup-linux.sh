#!/usr/bin/env bash
set -euo pipefail

if ! command -v apt-get >/dev/null 2>&1; then
    printf 'This setup script requires apt-get (Ubuntu or Debian).\n' >&2
    exit 1
fi

packages=(
    build-essential
    cmake
    pkg-config
    libgstreamer1.0-dev
    libgstreamer-plugins-base1.0-dev
    gstreamer1.0-tools
    gstreamer1.0-plugins-base
    gstreamer1.0-plugins-good
    gstreamer1.0-plugins-bad
    gstreamer1.0-plugins-ugly
    gstreamer1.0-libav
    gstreamer1.0-x
    frei0r-plugins
    v4l-utils
)

sudo apt-get update
sudo apt-get install -y "${packages[@]}"
