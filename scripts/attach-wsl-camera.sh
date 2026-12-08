#!/usr/bin/env bash
set -euo pipefail

if [[ ! -r /proc/sys/kernel/osrelease ]] \
    || ! grep -qi microsoft /proc/sys/kernel/osrelease; then
    printf 'Camera passthrough is only available from WSL.\n' >&2
    exit 1
fi

for command_name in powershell.exe wslpath; do
    if ! command -v "$command_name" >/dev/null 2>&1; then
        printf '%s is unavailable. Check that Windows interop is enabled in WSL.\n' \
            "$command_name" >&2
        exit 1
    fi
done

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
windows_script=$(wslpath -w "$script_dir/setup-wsl-camera.ps1")
powershell_args=(-NoProfile -ExecutionPolicy Bypass -File "$windows_script")
if [[ -n "${CAMERA_BUSID:-}" ]]; then
    powershell_args+=(-BusId "$CAMERA_BUSID")
fi
powershell.exe "${powershell_args[@]}" "$@"

command -v modprobe >/dev/null 2>&1 || {
    printf 'modprobe is unavailable; cannot initialize the webcam driver.\n' >&2
    exit 1
}
command -v udevadm >/dev/null 2>&1 || {
    printf 'udevadm is unavailable; run make setup to install udev.\n' >&2
    exit 1
}

udevd_path=''
for candidate in /lib/systemd/systemd-udevd /usr/lib/systemd/systemd-udevd /lib/udev/udevd; do
    if [[ -x "$candidate" ]]; then
        udevd_path=$candidate
        break
    fi
done
if [[ -z "$udevd_path" ]]; then
    printf 'The udev daemon is unavailable; run make setup to install udev.\n' >&2
    exit 1
fi

sudo -A modprobe uvcvideo
if [[ ! -S /run/udev/control ]]; then
    sudo -A "$udevd_path" --daemon
fi

for attempt in {1..20}; do
    [[ -S /run/udev/control ]] && break
    sleep 0.1
done
if [[ ! -S /run/udev/control ]]; then
    printf 'The udev daemon did not start; camera device rules cannot be applied.\n' >&2
    exit 1
fi

sudo -A udevadm trigger --action=add --subsystem-match=video4linux
sudo -A udevadm settle

shopt -s nullglob
video_devices=(/dev/video*)
shopt -u nullglob
if ((${#video_devices[@]} == 0)); then
    printf 'No V4L2 camera devices appeared after attachment. Check that the selected USB device is a webcam.\n' >&2
    exit 1
fi

sudo -A chgrp video "${video_devices[@]}"
sudo -A chmod 660 "${video_devices[@]}"
printf 'Camera driver and video-device permissions are ready for this WSL session.\n'
