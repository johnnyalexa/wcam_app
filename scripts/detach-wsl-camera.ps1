param(
    [string]$BusId
)

$ErrorActionPreference = "Stop"
. "$PSScriptRoot\wsl-camera-common.ps1"

try {
    $devices = Get-WcamUsbDevices
    if (-not $BusId) {
        $attachedDevices = @($devices | Where-Object { $_.State -eq "Attached" })
        if ($attachedDevices.Count -eq 0) {
            Write-Host "No USB devices are attached to WSL; no action needed."
            exit 0
        }
        if ($attachedDevices.Count -eq 1) {
            $camera = $attachedDevices[0]
        } else {
            $camera = Select-WcamCamera -Devices $attachedDevices -ShowAllDevices
        }
    } else {
        $camera = Select-WcamCamera -Devices $devices -BusId $BusId
    }
    Write-Host ("Selected {0} (BUSID {1}, state: {2})." -f $camera.Name, $camera.BusId, $camera.State)

    if ($camera.State -ne "Attached") {
        Write-Host "Camera is not attached to WSL; no action needed."
        exit 0
    }

    Invoke-WcamUsbIpd -Arguments @("detach", "--busid", $camera.BusId)
    Write-Host "Camera detached from WSL and available to Windows."
} catch {
    Write-Error $_
    exit 1
}
