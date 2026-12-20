# Prepare a TF card for FangCunOS: MBR partition table + one FAT32 volume, then copy
# the test ELF to \FangCun\spike\hello.app.elf.
#
# Why this exists: the firmware's file system layer (ESP-IDF FatFs) is built without
# exFAT, and without exFAT it cannot read a GPT partition table either. A card that
# Windows formatted as exFAT, or that carries a GPT table, is reported by the device
# as "SD present but no FAT". FangCunOS never formats a card itself, so it is done here,
# on the PC, where you can see what is being erased.
#
#   powershell -ExecutionPolicy Bypass -File tools\prepare_card.ps1 -DriveLetter G             # CHECK ONLY
#   powershell -ExecutionPolicy Bypass -File tools\prepare_card.ps1 -DriveLetter G -Wipe       # erase + format + copy
#   powershell -ExecutionPolicy Bypass -File tools\prepare_card.ps1 -DriveLetter G -CopyOnly   # card is already FAT32: just copy
#   powershell -ExecutionPolicy Bypass -File tools\prepare_card.ps1 -DiskNumber 1 -Wipe       # card has no volume / drive letter
#                                                                       (e.g. an earlier -Wipe stopped half way)
#
# -Wipe ERASES THE WHOLE CARD. It needs an elevated PowerShell (the script relaunches
# itself elevated and Windows asks for consent). Before erasing it refuses unless:
#   - the disk is on a USB / SD / MMC bus, is not a system or boot disk, and is <= 256 GB;
#   - the volume holds nothing but "System Volume Information" (override: -AllowNonEmpty);
#   - you type WIPE when asked.

param(
    [string]$DriveLetter = '',
    [int]$DiskNumber = -1,
    [switch]$Wipe,
    [switch]$CopyOnly,
    [switch]$AllowNonEmpty,
    [string]$Label = 'FANGCUN',
    [string]$Elf = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Elf) { $Elf = Join-Path $root 'main\m0\assets\hello.app.elf' }

function Fail($msg) { Write-Output "CARD: ABORT - $msg"; exit 1 }

$DriveLetter = $DriveLetter.TrimEnd(':').ToUpper()
if ($DiskNumber -ge 0) {
    if ($DriveLetter) { Fail 'give -DriveLetter or -DiskNumber, not both' }
    if (-not $Wipe) { Fail '-DiskNumber is only accepted together with -Wipe' }
} elseif ($DriveLetter -notmatch '^[D-Z]$') { Fail "drive letter must be D..Z, got '$DriveLetter'" }
if ($Wipe -and $CopyOnly) { Fail '-Wipe and -CopyOnly exclude each other' }
if (-not (Test-Path $Elf)) { Fail "ELF not found: $Elf" }

# ---- 1. identify the disk behind the drive letter ----
if ($DiskNumber -ge 0) {
    # A card with no usable volume. Only accepted when the disk carries no data partition at all.
    $disk = Get-Disk -Number $DiskNumber -ErrorAction SilentlyContinue
    if (-not $disk) { Fail "there is no disk $DiskNumber" }
    $dataParts = @(Get-Partition -DiskNumber $DiskNumber -ErrorAction SilentlyContinue |
        Where-Object { $_.Type -ne 'Reserved' })
    if ($dataParts.Count -gt 0) {
        Fail "disk $DiskNumber still has $($dataParts.Count) partition(s); use -DriveLetter for it instead"
    }
    $vol = $null
} else {
    $part = Get-Partition -DriveLetter $DriveLetter -ErrorAction SilentlyContinue
    if (-not $part) {
        Fail "no partition has drive letter $DriveLetter (if the card has no partition left, use -DiskNumber N -Wipe; Get-Disk lists the numbers)"
    }
    $disk = Get-Disk -Number $part.DiskNumber
    $vol = Get-Volume -DriveLetter $DriveLetter
}

$sizeGb = [math]::Round($disk.Size / 1GB, 2)
Write-Output ("CARD: {0}: is disk {1} '{2}', bus {3}, {4} GB, partition style {5}, file system {6}, label '{7}'" -f `
    $(if ($DriveLetter) { $DriveLetter } else { '(none)' }), $disk.Number, $disk.FriendlyName, $disk.BusType, $sizeGb, $disk.PartitionStyle, $vol.FileSystem, $vol.FileSystemLabel)

if ($disk.BusType -notin @('USB', 'SD', 'MMC')) { Fail "disk bus is $($disk.BusType); only USB / SD / MMC card readers are accepted" }
if ($disk.IsSystem -or $disk.IsBoot) { Fail 'this is a system or boot disk' }
if ($disk.Size -gt 256GB) { Fail "disk is $sizeGb GB; refusing anything above 256 GB" }
if ($disk.Number -eq 0) { Fail 'disk 0 is never accepted' }

$entries = @()
if ($DriveLetter) {
    $entries = @(Get-ChildItem -LiteralPath "${DriveLetter}:\" -Force -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -ne 'System Volume Information' })
}
if (-not $DriveLetter) {
    Write-Output 'CARD: the disk has no data partition'
} elseif ($entries.Count -eq 0) {
    Write-Output 'CARD: the volume is empty'
} else {
    Write-Output "CARD: the volume holds $($entries.Count) top-level item(s):"
    $entries | Select-Object -First 20 | ForEach-Object { Write-Output "CARD:   $($_.Name)" }
}

$usable = ($disk.PartitionStyle -eq 'MBR') -and $vol -and ($vol.FileSystem -eq 'FAT32')
if ($usable) {
    Write-Output 'CARD: already MBR + FAT32, the device can read it'
} else {
    Write-Output 'CARD: the device cannot read this card as it is (needs an MBR partition table and FAT32)'
}

function Copy-Elf {
    $dir = "${DriveLetter}:\FangCun\spike"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $dst = Join-Path $dir 'hello.app.elf'
    Copy-Item -LiteralPath $Elf -Destination $dst -Force
    $a = (Get-FileHash -LiteralPath $Elf -Algorithm SHA256).Hash
    $b = (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash
    if ($a -ne $b) { Fail 'the copied ELF does not match the source' }
    Write-Output "CARD: copied $Elf -> $dst ($((Get-Item $dst).Length) bytes, SHA-256 $($b.Substring(0, 16))...)"
}

if ($CopyOnly) {
    if (-not $usable) { Fail 'card is not MBR + FAT32; run with -Wipe first' }
    Copy-Elf
    Write-Output 'CARD: done. Eject the card before removing it.'
    exit 0
}

if (-not $Wipe) {
    Write-Output 'CARD: check only, nothing changed.'
    if ($usable) { Write-Output 'CARD: add -CopyOnly to copy the test ELF.' }
    else { Write-Output 'CARD: add -Wipe to erase the card, format it FAT32 and copy the test ELF.' }
    exit 0
}

# ---- 2. erase: needs elevation ----
if ($entries.Count -gt 0 -and -not $AllowNonEmpty) {
    Fail 'the volume is not empty; move the files away, or add -AllowNonEmpty to erase them'
}

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    Write-Output 'CARD: erasing needs administrator rights; relaunching elevated (Windows will ask for consent)'
    $argList = @('-NoProfile', '-NoExit', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"",
                 '-Wipe', '-Label', $Label, '-Elf', "`"$Elf`"")
    if ($DiskNumber -ge 0) { $argList += @('-DiskNumber', $DiskNumber) } else { $argList += @('-DriveLetter', $DriveLetter) }
    if ($AllowNonEmpty) { $argList += '-AllowNonEmpty' }
    Start-Process powershell -Verb RunAs -ArgumentList $argList
    exit 0
}

Write-Output ''
Write-Output ("CARD: about to ERASE disk {0} '{1}' ({2} GB) completely." -f $disk.Number, $disk.FriendlyName, $sizeGb)
$answer = Read-Host 'Type WIPE to continue, anything else to stop'
if ($answer -cne 'WIPE') { Fail 'not confirmed, nothing changed' }

$diskNumber = $disk.Number
Clear-Disk -Number $diskNumber -RemoveData -RemoveOEM -Confirm:$false
$disk = Get-Disk -Number $diskNumber
if ($disk.PartitionStyle -eq 'RAW') {
    Initialize-Disk -Number $diskNumber -PartitionStyle MBR
} elseif ($disk.PartitionStyle -ne 'MBR') {
    Set-Disk -Number $diskNumber -PartitionStyle MBR
}
Write-Output 'CARD: partition table is now MBR'

# The letter is not passed to New-Partition: many USB card readers keep their old letter
# on an empty "removable media" volume after the partition is gone, and New-Partition
# then fails with "The requested access path is already in use". So: create without a
# letter, try to get the old one back, otherwise take whatever Windows hands out.
$wantLetter = $DriveLetter
function New-CardPartition([switch]$Limit32) {
    Get-Partition -DiskNumber $diskNumber -ErrorAction SilentlyContinue |
        Remove-Partition -Confirm:$false -ErrorAction SilentlyContinue
    if ($Limit32) {
        $p = New-Partition -DiskNumber $diskNumber -Size 32000MB -MbrType FAT32
    } else {
        $p = New-Partition -DiskNumber $diskNumber -UseMaximumSize -MbrType FAT32
    }
    Start-Sleep -Seconds 2
    $num = $p.PartitionNumber
    $p = Get-Partition -DiskNumber $diskNumber -PartitionNumber $num
    if ($wantLetter -and ([string]$p.DriveLetter -ne $wantLetter)) {
        try { Set-Partition -DiskNumber $diskNumber -PartitionNumber $num -NewDriveLetter $wantLetter -ErrorAction Stop }
        catch { Write-Output "CARD: could not reuse ${wantLetter}: ($($_.Exception.Message.Trim())); taking a free letter" }
        $p = Get-Partition -DiskNumber $diskNumber -PartitionNumber $num
    }
    if ([string]$p.DriveLetter -notmatch '^[A-Z]$') {
        Add-PartitionAccessPath -DiskNumber $diskNumber -PartitionNumber $num -AssignDriveLetter
        Start-Sleep -Seconds 1
        $p = Get-Partition -DiskNumber $diskNumber -PartitionNumber $num
    }
    $letter = [string]$p.DriveLetter
    if ($letter -notmatch '^[D-Z]$') { Fail "the new partition did not get a usable drive letter ('$letter')" }
    $script:DriveLetter = $letter
    Write-Output "CARD: new partition is ${letter}:"
}

function Test-Fat32 {
    $v = Get-Volume -DriveLetter $DriveLetter -ErrorAction SilentlyContinue
    return ($v -and $v.FileSystem -eq 'FAT32')
}

# Whole card first. Older Windows builds refuse FAT32 above 32 GB; then fall back
# to a 32 GB partition (the rest of the card stays unallocated).
New-CardPartition
$ok = $false
try {
    Format-Volume -DriveLetter $DriveLetter -FileSystem FAT32 -NewFileSystemLabel $Label -Confirm:$false | Out-Null
    $ok = Test-Fat32
} catch {
    Write-Output "CARD: Format-Volume refused the full size ($($_.Exception.Message.Trim()))"
}
if (-not $ok) {
    & format.com "${DriveLetter}:" /FS:FAT32 /Q /V:$Label /Y | Out-Null
    $ok = ($LASTEXITCODE -eq 0) -and (Test-Fat32)
    if (-not $ok) { Write-Output 'CARD: format.com refused the full size too' }
}
if (-not $ok) {
    Write-Output 'CARD: falling back to a 32 GB FAT32 partition'
    New-CardPartition -Limit32
    Format-Volume -DriveLetter $DriveLetter -FileSystem FAT32 -NewFileSystemLabel $Label -Confirm:$false | Out-Null
    $ok = Test-Fat32
}
if (-not $ok) { Fail 'could not create a FAT32 volume; the card is erased but not formatted' }

$disk = Get-Disk -Number $diskNumber
$vol = Get-Volume -DriveLetter $DriveLetter
if ($disk.PartitionStyle -ne 'MBR') { Fail "partition style is $($disk.PartitionStyle), expected MBR" }
Write-Output ("CARD: formatted: MBR + FAT32, {0} GB, label '{1}'" -f [math]::Round($vol.Size / 1GB, 2), $vol.FileSystemLabel)

Copy-Elf
Write-Output 'CARD: done. Eject the card before removing it.'
exit 0
