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
windows_script=$(wslpath -w "$script_dir/detach-wsl-camera.ps1")
powershell_args=(-NoProfile -ExecutionPolicy Bypass -File "$windows_script")
if [[ -n "${CAMERA_BUSID:-}" ]]; then
    powershell_args+=(-BusId "$CAMERA_BUSID")
fi
exec powershell.exe "${powershell_args[@]}" "$@"
