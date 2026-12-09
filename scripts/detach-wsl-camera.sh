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
windows_script=$(wslpath -w "$script_dir/detach-wsl-camera.ps1")
powershell_args=(-NoProfile -ExecutionPolicy Bypass -File "$windows_script")
if [[ -n "${CAMERA_BUSID:-}" ]]; then
    powershell_args+=(-BusId "$CAMERA_BUSID")
fi
exec "$powershell_command" "${powershell_args[@]}" "$@"
