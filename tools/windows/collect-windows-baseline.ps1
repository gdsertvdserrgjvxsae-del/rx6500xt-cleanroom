# collect-windows-baseline.ps1
# Read-only Windows hardware / baseline collector for RX 6500 XT project (RUN-000-WIN).
# Does NOT modify registry, drivers, EFI, boot config, or device state.
[CmdletBinding()]
param(
    [string]$OutDir = (Join-Path $PSScriptRoot '..\..\evidence\WIN-000'),
    [string]$RunId = 'WIN-000',
    [string]$PhysicalPort = 'UNKNOWN',
    [string]$BiosSetupKey = ''
)
$ErrorActionPreference = 'SilentlyContinue'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

function Convert-Utf16Bytes($bytes) {
    if (-not $bytes) { return $null }
    return ([System.Text.Encoding]::Unicode.GetString([byte[]]$bytes).Trim([char]0))
}

$cs = Get-CimInstance Win32_ComputerSystem
$cpu = Get-CimInstance Win32_Processor
$bb = Get-CimInstance Win32_BaseBoard
$bios = Get-CimInstance Win32_BIOS
$os = Get-CimInstance Win32_OperatingSystem
$vc = Get-CimInstance Win32_VideoController

$displayDevices = foreach ($v in $vc) {
    $props = Get-PnpDeviceProperty -InstanceId $v.PNPDeviceID
    $pval = @{}
    foreach ($p in $props) { if ($p.KeyName) { $pval[$p.KeyName] = $p.Data } }
    $loc = $pval['DEVPKEY_Device_LocationInfo']
    $classKey = $null
    if ($v.PNPDeviceID -like 'PCI\VEN_1002&DEV_743F*') {
        $ck = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        $classKey = Get-ChildItem $ck | ForEach-Object {
            $it = Get-ItemProperty $_.PSPath
            if ($it.MatchingDeviceId -like '*DEV_743F*') { $it }
        } | Select-Object -First 1
    }
    [PSCustomObject]@{
        name = $v.Name
        pnpDeviceId = $v.PNPDeviceID
        status = $v.Status
        driverVersion = $v.DriverVersion
        releaseVersion = $classKey.'ReleaseVersion'
        biosPartNumber = Convert-Utf16Bytes $classKey.'HardwareInformation.BiosString'
        chipType = Convert-Utf16Bytes $classKey.'HardwareInformation.ChipType'
        adapterString = Convert-Utf16Bytes $classKey.'HardwareInformation.AdapterString'
        vramReportedBytes = $classKey.'HardwareInformation.qwMemorySize'
        currentResolution = if ($v.CurrentHorizontalResolution) { "$($v.CurrentHorizontalResolution)x$($v.CurrentVerticalResolution)@$($v.CurrentRefreshRate)Hz" } else { $null }
        locationInfo = $loc
        currentLinkSpeedRaw = $pval['DEVPKEY_PciDevice_CurrentLinkSpeed']
        currentLinkWidthRaw = $pval['DEVPKEY_PciDevice_CurrentLinkWidth']
        maxLinkSpeedRaw = $pval['DEVPKEY_PciDevice_MaxLinkSpeed']
        maxLinkWidthRaw = $pval['DEVPKEY_PciDevice_MaxLinkWidth']
        hardwareIds = $pval['DEVPKEY_Device_HardwareIds']
        compatibleIds = $pval['DEVPKEY_Device_CompatibleIds']
        notes = 'Windows DEVPKEY link speed/width enum values are raw API codes; cross-check electrical width (Navi 24 is PCIe x4) in GPU-Z/lspci. Win32_VideoController AdapterRAM is capped near 4 GiB.'
    }
}

$amdPci = Get-CimInstance Win32_PnPEntity | Where-Object { $_.DeviceID -like 'PCI\VEN_1002*' } | ForEach-Object {
    [PSCustomObject]@{ name = $_.Name; deviceId = $_.DeviceID; pnpClass = $_.PNPClass; status = $_.Status }
}

$monitors = Get-CimInstance -Namespace root\wmi -Class WmiMonitorID | ForEach-Object {
    $name = if ($_.UserFriendlyName) { [System.Text.Encoding]::ASCII.GetString($_.UserFriendlyName).Trim([char]0) } else { $null }
    $rawSer = if ($_.SerialNumberID) { [System.Text.Encoding]::ASCII.GetString($_.SerialNumberID).Trim([char]0) } else { '' }
    # Redact serial per project policy: keep only a non-reversible short hash for uniqueness checks
    $serHash = if ($rawSer) { (Get-FileHash -Algorithm SHA256 -InputStream ([System.IO.MemoryStream]::new([System.Text.Encoding]::ASCII.GetBytes($rawSer)))).Hash.Substring(0,12) } else { $null }
    [PSCustomObject]@{ instanceName = $_.InstanceName; name = $name; serialSha256Prefix = $serHash; serialRedacted = $true }
}

$disks = Get-Disk | ForEach-Object {
    $d = $_
    $parts = Get-Partition -DiskNumber $d.Number | ForEach-Object {
        [PSCustomObject]@{
            partitionNumber = $_.PartitionNumber
            driveLetter = $_.DriveLetter
            gptType = $_.GptType
            sizeGiB = [math]::Round($_.Size / 1GB, 2)
        }
    }
    [PSCustomObject]@{
        number = $d.Number
        model = $d.FriendlyName
        busType = $d.BusType
        partitionStyle = $d.PartitionStyle
        sizeGiB = [math]::Round($d.Size / 1GB, 1)
        partitions = $parts
    }
}

$nicAdapters = Get-CimInstance Win32_NetworkAdapter | Where-Object { $_.PhysicalAdapter -eq $true } | ForEach-Object {
    $macHash = $null
    if ($_.MACAddress) {
        $ms = [System.IO.MemoryStream]::new([System.Text.Encoding]::ASCII.GetBytes($_.MACAddress))
        $macHash = (Get-FileHash -Algorithm SHA256 -InputStream $ms).Hash.Substring(0,12)
    }
    [PSCustomObject]@{
        name = $_.Name
        netConnectionID = $_.NetConnectionID
        linkConnected = ($_.NetConnectionStatus -eq 2)
        pnpDeviceId = $_.PNPDeviceID
        macSha256Prefix = $macHash
        macRedacted = $true
    }
}

$vbs = Get-CimInstance -ClassName Win32_DeviceGuard -Namespace root\Microsoft\Windows\DeviceGuard
$secureBoot = $null
try { $secureBoot = Confirm-SecureBootUEFI } catch { $secureBoot = "unverified: $($_.Exception.Message)" }
$bcdeditRaw = (bcdedit /enum '{current}' 2>&1) | Out-String
$hypervisorLaunch = if ($bcdeditRaw -match 'hypervisorlaunchtype\s+(\S+)') { $Matches[1] } else { $null }

$baseline = [ordered]@{
    runId = $RunId
    capturedAtLocal = (Get-Date).ToString('yyyy-MM-ddTHH:mm:sszzz')
    scope = 'Windows bare-metal inventory only; macOS is not installed on this disk set (checked via GPT partition types). No EFI/driver/GPU settings modified.'
    os = [PSCustomObject]@{ caption = $os.Caption; version = $os.Version; build = $os.BuildNumber; arch = $os.OSArchitecture }
    computer = [PSCustomObject]@{ manufacturer = $cs.Manufacturer; model = $cs.Model; ramBytes = $cs.TotalPhysicalMemory; hypervisorPresent = $cs.HypervisorPresent }
    cpu = $cpu | ForEach-Object { [PSCustomObject]@{ name = $_.Name; cores = $_.NumberOfCores; logicalProcessors = $_.NumberOfLogicalProcessors; hasIntegratedGpuAssumed = ($_.Name -notmatch 'F$') } }
    motherboard = [PSCustomObject]@{ manufacturer = $bb.Manufacturer; product = $bb.Product; version = $bb.Version }
    bios = [PSCustomObject]@{ vendor = $bios.Manufacturer; version = $bios.SMBIOSBIOSVersion; releaseDate = $bios.ReleaseDate }
    bootSecurity = [PSCustomObject]@{
        secureBoot = $secureBoot
        virtualizationBasedSecurityStatus = $vbs.VirtualizationBasedSecurityStatus
        securityServicesRunning = $vbs.SecurityServicesRunning
        hypervisorLaunchType = $hypervisorLaunch
        note = 'Secure Boot read may require elevated PowerShell; hypervisor/VBS active status matters for local VM build options.'
    }
    displayControllers = $displayDevices
    amdPciFunctions = $amdPci
    monitors = $monitors
    networkAdapters = $nicAdapters
    disks = $disks
    macOsPartitionPresent = [bool]($disks.partitions.gptType -match '7c3457ef|48465300')
    physicalPortOnGpu = $PhysicalPort
    biosSetupKeyReported = $BiosSetupKey
}

$jsonPath = Join-Path $OutDir 'baseline.json'
$baseline | ConvertTo-Json -Depth 8 | Out-File -LiteralPath $jsonPath -Encoding utf8
$sha = (Get-FileHash -Algorithm SHA256 -LiteralPath $jsonPath).Hash
Write-Host "Wrote $jsonPath"
Write-Host "SHA256 $sha"
exit 0
