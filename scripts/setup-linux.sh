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
    udev
    usbutils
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
    local setup_user
    setup_user=${SUDO_USER:-$(id -un)}

    if [[ "$setup_user" == root ]]; then
        printf 'Could not identify a non-root account for camera access setup.\n' >&2
        return 1
    fi

    if ! getent group video >/dev/null; then
        printf 'The video group does not exist; cannot configure camera access.\n' >&2
        return 1
    fi

    if [[ " $(id -nG "$setup_user") " == *" video "* ]]; then
        printf '%s is already a member of the video group.\n' "$setup_user"
    else
        sudo usermod -aG video "$setup_user"
        printf '%s was added to the video group.\n' "$setup_user"
    fi

    if [[ " $(id -nG "$setup_user") " != *" video "* ]]; then
        printf 'Failed to confirm that %s belongs to the video group.\n' "$setup_user" >&2
        return 1
    fi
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

    printf 'WSL detected. Attaching a USB webcam makes it unavailable to Windows.\n'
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

start_refreshed_login_shell()
{
    local setup_user login_shell
    setup_user=${SUDO_USER:-$(id -un)}
    login_shell=$(getent passwd "$setup_user" | cut -d: -f7)

    if [[ -z "$login_shell" || ! -x "$login_shell" ]]; then
        printf 'Could not find a usable login shell for %s.\n' "$setup_user" >&2
        return 1
    fi

    if [[ ! -t 0 || ! -t 1 ]]; then
        printf 'To use the updated group without restarting WSL, run: sudo -u %q -H env PATH=%q %q -l\n' \
            "$setup_user" "$PATH" "$login_shell"
        return
    fi

    printf 'Starting a fresh login shell in %s with updated group access; run exit to return.\n' \
        "$PWD"
    exec sudo -u "$setup_user" -H env "PATH=$PATH" "$login_shell" -l
}

check_camera_device_access()
{
    local setup_user device device_permissions current_access refreshed_access
    local current_has_access=0 refreshed_has_access=0 no_video_devices=0
    local -a video_devices=()
    setup_user=${SUDO_USER:-$(id -un)}

    if [[ " $(id -nG) " == *" video "* ]]; then
        printf 'Current setup session has the video group active.\n'
    else
        printf 'Current setup session does not have the video group active.\n'
    fi

    shopt -s nullglob
    video_devices=(/dev/video*)
    shopt -u nullglob

    if ((${#video_devices[@]} == 0)); then
        no_video_devices=1
        printf 'No /dev/video* devices found; camera attachment or driver setup is still needed.\n'
    else
        for device in "${video_devices[@]}"; do
            device_permissions=$(stat -c '%A %U:%G' "$device")
            if [[ -r "$device" && -w "$device" ]]; then
                current_access=yes
                current_has_access=1
            else
                current_access=no
            fi

            if sudo -u "$setup_user" bash -c \
                '[[ -r "$1" && -w "$1" ]]' _ "$device"; then
                refreshed_access=yes
                refreshed_has_access=1
            else
                refreshed_access=no
            fi

            printf '%s (%s): current session access=%s; refreshed user access=%s\n' \
                "$device" "$device_permissions" "$current_access" "$refreshed_access"
        done

        if ((refreshed_has_access)); then
            printf 'Camera device permissions are usable by a fresh process for %s.\n' \
                "$setup_user"
        else
            printf 'The account is in video, but it cannot access these device nodes even in a fresh process. Check their owner/group/mode or rerun make attach-camera in WSL.\n' >&2
        fi

        if ((!current_has_access && refreshed_has_access)); then
            printf 'Only the current shell has stale group permissions; a full WSL shutdown is not needed.\n'
        elif ((!refreshed_has_access)); then
            printf 'This is a device-node permission problem, not just a stale login session; restarting WSL alone will not fix it.\n' >&2
        fi
    fi

    if [[ -n "${SUDO_USER:-}" && "$setup_user" != root ]] \
        && { ((refreshed_has_access)) || ((no_video_devices)); }; then
        start_refreshed_login_shell
    elif ((!current_has_access && refreshed_has_access)); then
        start_refreshed_login_shell
    elif ((no_video_devices)) \
        && [[ " $(id -nG) " != *" video "* ]]; then
        start_refreshed_login_shell
    fi
}

configure_camera_group_access
configure_wsl_camera_attachment
check_camera_device_access
