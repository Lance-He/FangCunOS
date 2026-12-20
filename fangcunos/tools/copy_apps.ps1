# Copy the packed apps (build\sdcard\FangCun\apps\<id>\) to a TF card
# (M2 implementation spec in docs/03_design, section 7).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\copy_apps.ps1 -DriveLetter G          # check only
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\copy_apps.ps1 -DriveLetter G -Write   # copy
#
# Without -Write nothing is written: the script checks the drive and lists what it
# would copy. It accepts only a removable disk with a FAT32 file system and stops
# otherwise. With -Write it replaces only the FangCunOS\apps\<id>\ directories it
# brings; nothing else on the card is deleted or changed. It never formats.
# Build the apps first with tools\build_apps.ps1.

param(
    [Parameter(Mandatory = $true)][string]$DriveLetter,
    [switch]$Write
)

$ErrorActionPreference = 'Stop'
$fangcunos = Split-Path -Parent $PSScriptRoot
$src = Join-Path $fangcunos 'build\sdcard\FangCun\apps'

$letter = $DriveLetter.TrimEnd(':', '\').ToUpper()
if ($letter -notmatch '^[A-Z]$') { Write-Host "STOP  -DriveLetter must be one letter, got '$DriveLetter'"; exit 2 }
if ($letter -eq 'C') { Write-Host "STOP  C: is the system disk"; exit 2 }

$vol = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='${letter}:'"
if ($null -eq $vol) { Write-Host "STOP  drive ${letter}: not found"; exit 2 }
# DriveType 2 = removable disk.
if ($vol.DriveType -ne 2) { Write-Host "STOP  ${letter}: is not a removable disk (DriveType=$($vol.DriveType))"; exit 2 }
if ([string]::IsNullOrEmpty($vol.FileSystem)) { Write-Host "STOP  ${letter}: has no medium or no file system (card inserted?)"; exit 2 }
if ($vol.FileSystem -ne 'FAT32') { Write-Host "STOP  ${letter}: is $($vol.FileSystem), FangCunOS needs FAT32 (this script never formats)"; exit 2 }
Write-Host ("card  {0}:  label='{1}'  {2}  free {3:N1} GB of {4:N1} GB" -f $letter, $vol.VolumeName, $vol.FileSystem,
    ($vol.FreeSpace / 1GB), ($vol.Size / 1GB))

if (-not (Test-Path $src)) { Write-Host "STOP  $src not found: run tools\build_apps.ps1 first"; exit 2 }
$apps = Get-ChildItem -Directory $src
if ($apps.Count -eq 0) { Write-Host "STOP  no apps in $src"; exit 2 }

$destRoot = "${letter}:\FangCun\apps"
$total = 0
foreach ($app in $apps) {
    $files = Get-ChildItem -File $app.FullName
    $bytes = ($files | Measure-Object -Property Length -Sum).Sum
    $total += $bytes
    $dest = Join-Path $destRoot $app.Name
    $state = if (Test-Path $dest) { 'replace' } else { 'new' }
    Write-Host ("  {0,-8} {1}\  ({2} files, {3} B)" -f $state, $dest, $files.Count, $bytes)
}
if ($total -gt $vol.FreeSpace) { Write-Host "STOP  not enough free space"; exit 2 }

if (-not $Write) {
    Write-Host "check only: nothing written. Add -Write to copy."
    exit 0
}

New-Item -ItemType Directory -Force -Path $destRoot | Out-Null
foreach ($app in $apps) {
    $dest = Join-Path $destRoot $app.Name
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item -Path (Join-Path $app.FullName '*') -Destination $dest
    Write-Host "copied $($app.Name)"
}
Write-Host "done. Eject the card safely before removing it."
exit 0
