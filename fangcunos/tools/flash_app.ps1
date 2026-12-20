# Write the FangCunOS application image to a Read Pico, application partition only.
#
#   powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1               # CHECK ONLY, writes nothing
#   powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write        # back up, then write
#   powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write -Port COM7
#   powershell -ExecutionPolicy Bypass -File tools\flash_app.ps1 -Write -Restore backups\app_xxx.bin
#
# Without -Write the script stops after step 2: it only reads from the device.
# (Writing used to be the default; a run meant as a rehearsal then flashed a device
# that happened to be connected. Writing now has to be asked for.)
#
# What it does, in order, stopping at the first failure:
#   1. find the device (USB VID 303A / PID 1001) and handshake (read-only)
#   2. read the partition table from the device and require it to be byte-identical
#      to the one this project builds (so 0x10000 really is the app partition).
#      A device that still has the pre-M4 table (tools\partitions_16M_old.bin) is told
#      to run tools\migrate_partitions.ps1 first; this script never migrates.
#   3. back up the current application partition (0x10000, 4 MB) to backups\
#   4. write build\fangcunos.bin to 0x10000 and blank the otadata region (0x910000, 8 KB
#      of 0xFF) in the same esptool run, then verify. Blank otadata means "boot
#      factory", so the image just written is the one that starts, even if an OTA
#      slot had been selected before.
#   5. capture the boot log to build\boot_log.txt (esptool resets the chip after writing)
#
# Before anything is written, tools\version_guard.py requires the image's version to be
# greater than the last flashed one (tools\flash_history.csv); a successful write is recorded.
#
# It never writes 0x0 (bootloader) or 0x8000 (partition table), never erases the
# chip, and never touches NVS. Images over 3 MB get a warning: they still fit the
# 4 MB factory partition but cannot be installed over Wi-Fi (OTA slots are 3 MB).
# -Restore writes a backup file back to 0x10000.

param(
    [string]$Port = '',
    [string]$Restore = '',
    [switch]$Write,
    [switch]$SkipBackup,
    [int]$LogSeconds = 150,
    [string]$Until = 'M1: done'
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_idf_env.ps1"

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$AppOffset   = '0x10000'
$AppSize     = '0x400000'
$TableOffset = '0x8000'
$TableSize   = '0xC00'
$OtaDataOffset = '0x910000'
$OtaDataSize   = 0x2000
$OtaSlotSize   = 0x300000

function Fail($msg) { Write-Output "FLASH: ABORT - $msg"; exit 1 }

# ---- 1. device ----
if (-not $Port) {
    $dev = Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.PNPDeviceID -match 'VID_303A&PID_1001' -and $_.Name -match '\((COM\d+)\)' } |
        Select-Object -First 1
    if (-not $dev) { Fail 'no Read Pico found (USB VID 303A / PID 1001). Connect it by USB and power it on.' }
    $null = $dev.Name -match '\((COM\d+)\)'
    $Port = $Matches[1]
}
if ($Port -notmatch '^COM\d+$') { Fail "port must look like COM7, got '$Port'" }
Write-Output "FLASH: device on $Port"

function Esptool { & python -m esptool --chip esp32s3 -p $Port -b 460800 @args; return }

Esptool --after no-reset chip-id
if ($LASTEXITCODE -ne 0) { Fail 'handshake failed' }

# ---- 2. partition table must match ----
$image = if ($Restore) { (Resolve-Path $Restore).Path } else { Join-Path $root 'build\fangcunos.bin' }
if (-not (Test-Path $image)) { Fail "image not found: $image" }
$imageSize = (Get-Item $image).Length
if ($imageSize -gt 0x400000) { Fail "image is $imageSize bytes, larger than the 4 MB app partition" }
if ((Get-Content $image -Encoding Byte -TotalCount 1)[0] -ne 0xE9) { Fail 'image does not start with the ESP app magic 0xE9' }
if ($imageSize -gt $OtaSlotSize) {
    Write-Output "FLASH: WARNING - image is $imageSize bytes, over the 3 MB OTA slot; it can be flashed by USB but not installed over Wi-Fi"
}

# Version rule (the version rule in docs/03_design): the image's version must be greater than the
# last flashed one. -Restore writes an old backup back, so it is exempt.
if (-not $Restore) {
    & python "$PSScriptRoot\version_guard.py" check $image
    if ($LASTEXITCODE -ne 0) { Fail 'version check failed: bump PROJECT_VER in CMakeLists.txt and rebuild' }
}

$ourTable = Join-Path $root 'build\partition_table\partition-table.bin'
if (-not (Test-Path $ourTable)) { Fail 'build\partition_table\partition-table.bin missing; build first' }
$devTable = Join-Path $root 'build\device_partition_table.bin'
Esptool --after no-reset read-flash $TableOffset $TableSize $devTable
if ($LASTEXITCODE -ne 0) { Fail 'could not read the partition table from the device' }
$oldTable = Join-Path $PSScriptRoot 'partitions_16M_old.bin'
$devHash = (Get-FileHash $devTable).Hash
if ((Test-Path $oldTable) -and $devHash -eq (Get-FileHash $oldTable).Hash -and
    $devHash -ne (Get-FileHash $ourTable).Hash) {
    Fail 'the device still has the old (pre-M4) partition table. Run tools\migrate_partitions.ps1 first (read-only check, then -Write); this script does not change the table.'
}
if ($devHash -ne (Get-FileHash $ourTable).Hash) {
    Fail "partition table on the device differs from this project's; refusing to write (see $devTable)"
}
Write-Output 'FLASH: partition table on device matches'

if (-not $Write) {
    Write-Output "FLASH: check only, nothing written. Image would be $image ($imageSize bytes) at $AppOffset."
    Write-Output 'FLASH: add -Write to back up the current application and write.'
    exit 0
}

# ---- 3. backup ----
if (-not $Restore -and -not $SkipBackup) {
    $backupDir = Join-Path $root 'backups'
    New-Item -ItemType Directory -Force $backupDir | Out-Null
    $backup = Join-Path $backupDir ("app_{0}.bin" -f (Get-Date -Format 'yyyyMMdd_HHmmss'))
    Esptool --after no-reset read-flash $AppOffset $AppSize $backup
    if ($LASTEXITCODE -ne 0) { Fail 'backup of the current application failed' }
    if ((Get-Item $backup).Length -ne 0x400000) { Fail 'backup has the wrong size' }
    Write-Output "FLASH: current application saved to $backup"
}

# ---- 4. write the application partition, and blank otadata so factory boots ----
$blankOtaData = Join-Path $root 'build\otadata_blank.bin'
$ffBytes = New-Object byte[] $OtaDataSize
for ($i = 0; $i -lt $OtaDataSize; $i++) { $ffBytes[$i] = 0xFF }
[System.IO.File]::WriteAllBytes($blankOtaData, $ffBytes)
Write-Output "FLASH: writing $image ($imageSize bytes) to $AppOffset, blank otadata to $OtaDataOffset"
Esptool --before default-reset --after hard-reset write-flash $AppOffset $image $OtaDataOffset $blankOtaData
if ($LASTEXITCODE -ne 0) { Fail 'write failed' }
Write-Output 'FLASH: written and verified'
if (-not $Restore) { & python "$PSScriptRoot\version_guard.py" record $image --method usb }

# ---- 5. capture the boot log ----
$log = Join-Path $root 'build\boot_log.txt'
& python "$PSScriptRoot\serial_log.py" --port $Port --seconds $LogSeconds --out $log --until $Until
Write-Output "FLASH: boot log saved to $log"
exit 0
