#!/usr/bin/env bash
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)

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
    libgstreamer-plugins-bad1.0-dev
    gstreamer1.0-tools
    gstreamer1.0-plugins-base
    gstreamer1.0-plugins-good
    gstreamer1.0-plugins-bad
    gstreamer1.0-plugins-ugly
    gstreamer1.0-libav
    gstreamer1.0-nice
    gstreamer1.0-x
    libjson-glib-dev
    frei0r-plugins
    v4l-utils
)

sudo apt-get update
if apt-cache show libsoup-3.0-dev >/dev/null 2>&1; then
    packages+=(libsoup-3.0-dev)
else
    packages+=(libsoup2.4-dev)
fi
sudo apt-get install -y "${packages[@]}"

configure_camera_group_access()
{
    local setup_user response
    setup_user=${SUDO_USER:-$(id -un)}

    if [[ "$setup_user" == root ]]; then
        printf 'Could not identify a non-root account for camera access setup; skipping.\n'
        return
    fi

    if ! getent group video >/dev/null; then
        printf 'The video group does not exist; skipping camera access setup.\n'
        return
    fi

    if [[ " $(id -nG "$setup_user") " == *" video "* ]]; then
        printf '%s is already a member of the video group.\n' "$setup_user"
        return
    fi

    if [[ ! -t 0 ]]; then
        printf 'Skipping optional camera access setup in a non-interactive session.\n'
        printf 'To enable it later, run: sudo usermod -aG video %s\n' "$setup_user"
        return
    fi

    printf 'Adding %s to the video group grants access to video devices.\n' "$setup_user"
    if ! read -r -p 'Add this account to the video group? [y/N] ' response; then
        response=''
    fi
    case "${response,,}" in
        y|yes)
            sudo usermod -aG video "$setup_user"
            printf '%s was added to the video group. Close and reopen your login session for this to take effect.\n' "$setup_user"
            ;;
        *)
            printf 'Skipped camera access setup. To enable it later, run: sudo usermod -aG video %s\n' "$setup_user"
            ;;
    esac
}

configure_wsl_camera_attachment()
{
    local response
    if [[ ! -r /proc/sys/kernel/osrelease ]] \
        || ! grep -qi microsoft /proc/sys/kernel/osrelease; then
        return
    fi

    if [[ ! -t 0 ]]; then
        printf 'Skipping camera attachment in a non-interactive setup.\n'
        printf 'After setup, run: make attach-camera\n'
        return
    fi

    printf 'WSL detected. Attaching the Bison Integrated Camera makes it unavailable to Windows.\n'
    if ! read -r -p 'Attach the camera to WSL now? [Y/n] ' response; then
        response='n'
    fi

    case "${response,,}" in
        n|no)
            printf 'Skipped camera attachment. Run make attach-camera when ready.\n'
            ;;
        *)
            bash "$script_dir/attach-wsl-camera.sh"
            ;;
    esac
}

configure_camera_group_access
configure_wsl_camera_attachment
