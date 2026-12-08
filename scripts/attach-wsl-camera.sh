#!/usr/bin/env bash
set -euo pipefail

if [[ ! -r /proc/sys/kernel/osrelease ]] \
    || ! grep -qi microsoft /proc/sys/kernel/osrelease; then
    printf 'Camera passthrough is only available from WSL.\n' >&2
    exit 1
fi

if ! command -v wslpath >/dev/null 2>&1; then
    printf 'wslpath is unavailable; cannot locate the Windows camera helper.\n' >&2
    exit 1
fi

powershell_command=$(command -v powershell.exe || true)
if [[ -z "$powershell_command" ]]; then
    for candidate in \
        /mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe \
        /mnt/c/WINDOWS/System32/WindowsPowerShell/v1.0/powershell.exe; do
        if [[ -x "$candidate" ]]; then
            powershell_command=$candidate
            break
        fi
    done
fi
if [[ -z "$powershell_command" ]]; then
    printf 'powershell.exe is unavailable in PATH and its standard WSL path. Check that Windows interop is enabled in WSL.\n' \
        >&2
    exit 1
fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
windows_script=$(wslpath -w "$script_dir/setup-wsl-camera.ps1")
powershell_args=(-NoProfile -ExecutionPolicy Bypass -File "$windows_script")
if [[ -n "${CAMERA_BUSID:-}" ]]; then
    powershell_args+=(-BusId "$CAMERA_BUSID")
fi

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

run_privileged()
{
    if ((EUID == 0)); then
        "$@"
    else
        sudo "$@"
    fi
}

if ((EUID != 0)); then
    command -v sudo >/dev/null 2>&1 || {
        printf 'sudo is required to initialize the webcam driver and permissions.\n' >&2
        exit 1
    }
    if ! sudo -v; then
        printf 'Could not obtain administrator privileges for webcam setup.\n' >&2
        exit 1
    fi
fi

"$powershell_command" "${powershell_args[@]}" "$@"

run_privileged modprobe uvcvideo
if [[ ! -S /run/udev/control ]]; then
    run_privileged "$udevd_path" --daemon
fi

for attempt in {1..20}; do
    [[ -S /run/udev/control ]] && break
    sleep 0.1
done
if [[ ! -S /run/udev/control ]]; then
    printf 'The udev daemon did not start; camera device rules cannot be applied.\n' >&2
    exit 1
fi

run_privileged udevadm trigger --action=add --subsystem-match=video4linux
run_privileged udevadm settle

video_devices=()
for attempt in {1..30}; do
    shopt -s nullglob
    video_devices=(/dev/video*)
    shopt -u nullglob
    ((${#video_devices[@]} > 0)) && break
    sleep 0.1
done
if ((${#video_devices[@]} == 0)); then
    printf 'No V4L2 camera device appeared within 3 seconds after attachment. Check that the selected USB device is a webcam.\n' >&2
    exit 1
fi

run_privileged chgrp video "${video_devices[@]}"
run_privileged chmod 660 "${video_devices[@]}"
printf 'Camera driver and video-device permissions are ready for this WSL session.\n'
