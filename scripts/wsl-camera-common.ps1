$script:WcamCameraVidPid = "5986:212b"

function Get-WcamUsbDevices {
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        $output = & usbipd list 2>&1
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }

    if ($exitCode -ne 0) {
        throw "usbipd list failed: $($output -join [Environment]::NewLine)"
    }

    $devices = @(
        foreach ($line in $output) {
            $text = [string]$line
            if ($text -match '^\s*(?<BusId>\d+-\d+)\s+(?<VidPid>[0-9a-fA-F]{4}:[0-9a-fA-F]{4})\s+(?<Name>.+?)\s{2,}(?<State>Not shared|Shared(?: \(forced\))?|Attached)\s*$') {
                [PSCustomObject]@{
                    BusId = $Matches.BusId
                    VidPid = $Matches.VidPid.ToLowerInvariant()
                    Name = $Matches.Name.Trim()
                    State = $Matches.State
                }
            }
        }
    )

    if ($devices.Count -eq 0) {
        throw "Could not read any USB devices from 'usbipd list'. Check the usbipd output format."
    }
    return $devices
}

function Select-WcamCamera {
    param(
        [Parameter(Mandatory = $true)]
        [object[]]$Devices,
        [string]$BusId,
        [switch]$ShowAllDevices
    )

    if ($BusId) {
        if ($BusId -notmatch '^\d+-\d+$') {
            throw "Invalid BUSID '$BusId'. Expected a value such as 1-6."
        }
        $selectedDevices = @($Devices | Where-Object { $_.BusId -eq $BusId })
        if ($selectedDevices.Count -ne 1) {
            throw "USB device '$BusId' was not found. Run 'usbipd list' and pass a current BUSID."
        }
        return $selectedDevices[0]
    }

    if ($ShowAllDevices) {
        $candidates = $Devices
        Write-Host "Select a USB device:"
    } else {
        $knownCameras = @($Devices | Where-Object { $_.VidPid -eq $script:WcamCameraVidPid })
        if ($knownCameras.Count -eq 1) {
            return $knownCameras[0]
        }

        if ($knownCameras.Count -gt 1) {
            $candidates = $knownCameras
            Write-Host "Multiple Bison cameras found:"
        } else {
            $candidates = $Devices
            Write-Host "No default Bison camera found. Select the webcam from the available USB devices:"
        }
    }

    for ($index = 0; $index -lt $candidates.Count; $index++) {
        Write-Host ("  {0}. {1}  BUSID {2}  ({3})" -f ($index + 1), $candidates[$index].Name, $candidates[$index].BusId, $candidates[$index].State)
    }
    $choice = Read-Host "Select device number"
    $selectedIndex = 0
    if ((-not [int]::TryParse($choice, [ref]$selectedIndex)) -or $selectedIndex -lt 1 -or $selectedIndex -gt $candidates.Count) {
        throw "Invalid device selection '$choice'."
    }
    return $candidates[$selectedIndex - 1]
}

function Test-WcamAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Invoke-WcamUsbIpd {
    param(
        [Parameter(Mandatory = $true)]
        [string[]]$Arguments
    )

    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        $output = & usbipd @Arguments 2>&1
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }

    if ($output) {
        $output | ForEach-Object { Write-Host $_ }
    }
    if ($exitCode -ne 0) {
        $details = $output -join [Environment]::NewLine
        throw "usbipd $($Arguments -join ' ') failed with exit code $exitCode. $details"
    }
}
