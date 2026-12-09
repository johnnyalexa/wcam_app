param(
    [string]$BusId
)

$ErrorActionPreference = "Stop"
. "$PSScriptRoot\wsl-camera-common.ps1"

try {
    $devices = Get-WcamUsbDevices
    if (-not $BusId) {
        $cameraCandidates = @(
            $devices | Where-Object {
                $_.VidPid -eq $script:WcamCameraVidPid -or
                    $_.Name -match "webcam|camera"
            }
        )
        if ($cameraCandidates.Count -eq 1) {
            $camera = $cameraCandidates[0]
        } elseif ($cameraCandidates.Count -gt 1) {
            $camera = Select-WcamCamera -Devices $cameraCandidates -ShowAllDevices
        } else {
            $attachedDevices = @(
                $devices | Where-Object { $_.State -eq "Attached" }
            )
            if ($attachedDevices.Count -eq 1) {
                $camera = $attachedDevices[0]
            } elseif ($attachedDevices.Count -gt 1) {
                $camera = Select-WcamCamera -Devices $attachedDevices -ShowAllDevices
            } else {
                $camera = Select-WcamCamera -Devices $devices
            }
        }
    } else {
        $camera = Select-WcamCamera -Devices $devices -BusId $BusId
    }
    Write-Host ("Selected {0} (BUSID {1}, state: {2})." -f $camera.Name, $camera.BusId, $camera.State)

    if ($camera.State -eq "Attached") {
        Write-Host "Already attached to WSL; skipping."
        exit 0
    }

    if ($camera.State -eq "Not shared") {
        if (-not (Test-WcamAdministrator)) {
            Write-Host "Sharing this camera requires administrator permission. Approve the Windows prompt to continue."
            $scriptHost = (Get-Process -Id $PID).Path
            $arguments = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -BusId "{1}"' -f $PSCommandPath, $camera.BusId
            $process = Start-Process -FilePath $scriptHost -Verb RunAs -ArgumentList $arguments -Wait -PassThru
            exit $process.ExitCode
        }

        Invoke-WcamUsbIpd -Arguments @("bind", "--busid", $camera.BusId)
    } elseif ($camera.State -notlike "Shared*") {
        throw "Unexpected usbipd state '$($camera.State)' for BUSID $($camera.BusId)."
    }

    Write-Host "Attaching the camera to WSL..."
    Invoke-WcamUsbIpd -Arguments @("attach", "--wsl", "--busid", $camera.BusId)
    Write-Host "Camera attached. Verify from Ubuntu with: lsusb"
} catch {
    Write-Error $_
    exit 1
}
