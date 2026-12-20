# 小纸 Pico 分区表一次性迁移（M4，docs/03_design/M4_FCLink_设计.md 第 3 节，用户 2026-12-19 批准）。
#
#   powershell -ExecutionPolicy Bypass -File tools\migrate_partitions.ps1                 # 只读检查（默认），什么都不写
#   powershell -ExecutionPolicy Bypass -File tools\migrate_partitions.ps1 -Port COM6
#   powershell -ExecutionPolicy Bypass -File tools\migrate_partitions.ps1 -Write          # 检查通过后：备份、迁移、读回校验
#
# 只读检查（任何一项不对就停下，不写）：
#   1. 找到设备并握手（USB VID 303A / PID 1001；设备要醒着，在桌面上）
#   2. 读出 0x8000 的分区表（0xC00 字节），必须和 tools\partitions_16M_old.bin 逐字节相同；
#      已经是新表的，拒绝（只能从旧表迁移一次）
#   3. 闪存尾部 0x910000-0xFFFFFF 必须全是 0xFF（esptool verify-flash 对比全 0xFF 文件，只读）
#   4. 读出引导程序（0x0，只读），解析 IDF 版本，确认支持 otadata
#   5. 新分区表（build\partition_table\partition-table.bin）：前 4 项和旧表逐字节相同，
#      其余正好是设计第 3 节的 otadata / ota_0 / ota_1 / coredump
#   6. 新固件（build\fangcunos.bin）：0xE9 开头，不超过 factory 的 4 MB；超过 3 MB 给警告
#
# -Write 时，在检查全部通过之后：
#   7. 备份 0x8000 那一页（4 KB）和 factory（0x10000，4 MB）到 backups\
#   8. 写新分区表到 0x8000，写新固件到 0x10000（esptool 写后自带校验）
#   9. 读回 0x8000 和新表逐字节比对；otadata 是空的（第 3 步已确认），所以仍从 factory 启动
#
# 本脚本是唯一允许写 0x8000 的地方。它永远不写 0x0（引导程序），不擦整片，不碰 NVS 和 storage。

param(
    [string]$Port = '',
    [switch]$Write,
    [string]$Table = '',
    [string]$Image = ''
)

$ErrorActionPreference = 'Stop'
# Any error, including a statement-terminating one such as a parameter-binding
# failure inside an if condition (which 'Stop' alone does not end), stops here.
trap { Write-Output "MIGRATE: 停止 - 脚本异常：$_"; exit 1 }
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if (-not $Table) { $Table = Join-Path $root 'build\partition_table\partition-table.bin' }
if (-not $Image) { $Image = Join-Path $root 'build\fangcunos.bin' }

$TableAddr  = 0x8000
$TableLen   = 0xC00
$TailAddr   = 0x910000
$TailLen    = 0x6F0000          # 0x910000 .. 0xFFFFFF
$BootLen    = 0x8000
$FactoryAddr = 0x10000
$FactoryLen  = 0x400000
$OtaMax      = 0x300000
$OldTableFile = Join-Path $PSScriptRoot 'partitions_16M_old.bin'

function Fail($msg) { Write-Output "MIGRATE: 停止 - $msg"; exit 1 }
function Ok($msg) { Write-Output "MIGRATE: 通过 - $msg" }
function Hex($n) { '0x{0:X}' -f $n }

# 设计第 3 节的完整新表（名称, 类型, 子类型, 偏移, 大小）。
$Expected = @(
    @('nvs',      1, 0x02, 0x9000,   0x5000),
    @('phy_init', 1, 0x01, 0xE000,   0x1000),
    @('factory',  0, 0x00, 0x10000,  0x400000),
    @('storage',  1, 0x81, 0x410000, 0x500000),
    @('otadata',  1, 0x00, 0x910000, 0x2000),
    @('ota_0',    0, 0x10, 0x920000, 0x300000),
    @('ota_1',    0, 0x11, 0xC20000, 0x300000),
    @('coredump', 1, 0x03, 0xF20000, 0x10000)
)

function Parse-Table([byte[]]$b) {
    $list = @()
    for ($i = 0; $i + 32 -le $b.Length; $i += 32) {
        if ($b[$i] -eq 0xAA -and $b[$i + 1] -eq 0x50) {
            $label = [System.Text.Encoding]::ASCII.GetString($b, $i + 12, 16).TrimEnd([char]0)
            $list += ,@($label, [int]$b[$i + 2], [int]$b[$i + 3], [BitConverter]::ToUInt32($b, $i + 4), [BitConverter]::ToUInt32($b, $i + 8))
        } elseif ($b[$i] -eq 0xEB -and $b[$i + 1] -eq 0xEB) {
            continue    # MD5 项
        } else {
            break
        }
    }
    return ,$list
}

function Same-Bytes([byte[]]$a, [byte[]]$b, [int]$n) {
    if ($a.Length -lt $n -or $b.Length -lt $n) { return $false }
    for ($i = 0; $i -lt $n; $i++) { if ($a[$i] -ne $b[$i]) { return $false } }
    return $true
}

$temp = Join-Path $root 'build\migrate'
New-Item -ItemType Directory -Force $temp | Out-Null

# ---- 1. 设备 ----
. "$PSScriptRoot\_idf_env.ps1"
if (-not $Port) {
    $dev = Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.PNPDeviceID -match 'VID_303A&PID_1001' -and $_.Name -match '\((COM\d+)\)' } |
        Select-Object -First 1
    if (-not $dev) { Fail '没找到设备（USB VID 303A / PID 1001）。用 USB 连上、开机并解锁到桌面后再试。' }
    $null = $dev.Name -match '\((COM\d+)\)'
    $Port = $Matches[1]
}
if ($Port -notmatch '^COM\d+$') { Fail "端口要像 COM6，现在是 '$Port'" }
Write-Output "MIGRATE: 设备在 $Port"
function Esptool { & python -m esptool --chip esp32s3 -p $Port -b 460800 @args; return }
Esptool --after no-reset chip-id
if ($LASTEXITCODE -ne 0) { Fail '握手失败（设备锁屏浅睡时串口不响应，先唤醒到桌面）' }

function Read-Region([int]$addr, [int]$len, [string]$name) {
    $out = Join-Path $temp $name
    # Out-Host: esptool's text must not become part of this function's return value.
    Esptool --after no-reset read-flash (Hex $addr) (Hex $len) $out | Out-Host
    if ($LASTEXITCODE -ne 0) { Fail "读取 $(Hex $addr) 失败" }
    $bytes = [System.IO.File]::ReadAllBytes($out)
    if ($bytes.Length -ne $len) { Fail "读取 $(Hex $addr) 只得到 $($bytes.Length) 字节，应为 $len" }
    return ,$bytes
}

# ---- 2. 分区表必须是旧表 ----
if (-not (Test-Path $OldTableFile)) { Fail "缺少 $OldTableFile" }
$old = [System.IO.File]::ReadAllBytes($OldTableFile)
if (-not (Test-Path $Table)) { Fail "新分区表不存在：$Table（先构建）" }
$new = [System.IO.File]::ReadAllBytes($Table)
$dev = Read-Region $TableAddr $TableLen 'table.bin'
if (-not ($dev -is [byte[]])) { Fail '读出的分区表不是字节数组（脚本错误）' }
if ($dev.Length -lt $TableLen) { Fail "设备分区表只读到 $($dev.Length) 字节" }
if (Same-Bytes $dev $new $TableLen) { Fail '设备已经是新分区表，拒绝再次迁移' }
if (-not (Same-Bytes $dev $old $TableLen)) { Fail '设备分区表和 tools\partitions_16M_old.bin 不一致：不是已知的旧表，不迁移' }
Ok '设备分区表与旧表逐字节相同'

# ---- 3. 尾部全是 0xFF ----
# 先做一个同样长度的全 0xFF 文件（按 4 KB 块写，逐字节循环在 PowerShell 里太慢）。
$ff = Join-Path $temp 'tail_ff.bin'
$block = New-Object byte[] 4096
for ($i = 0; $i -lt $block.Length; $i++) { $block[$i] = 0xFF }
$fs = [System.IO.File]::Create($ff)
try { for ($n = 0; $n -lt $TailLen; $n += $block.Length) { $fs.Write($block, 0, $block.Length) } } finally { $fs.Close() }
Esptool --after no-reset verify-flash (Hex $TailAddr) $ff
if ($LASTEXITCODE -ne 0) { Fail "尾部 $(Hex $TailAddr)-0xFFFFFF 不全是 0xFF：那里有数据，不迁移" }
Ok "尾部 $(Hex $TailAddr)-0xFFFFFF 全是 0xFF"

# ---- 4. 引导程序版本 ----
$boot = Read-Region 0 $BootLen 'bootloader.bin'
if (-not ($boot -is [byte[]])) { Fail '读出的引导程序不是字节数组（脚本错误）' }
if ($boot.Length -lt 0x100 -or $boot[0] -ne 0xE9) { Fail '0x0 处不是 ESP 镜像（0xE9）' }
$idf = ''
# esp_bootloader_desc_t（IDF 5.1 起）：第一个段的开头，文件偏移 32；magic 0x50，idf_ver 在 +8。
if ($boot[32] -eq 0x50) {
    $idf = [System.Text.Encoding]::ASCII.GetString($boot, 40, 32).TrimEnd([char]0)
}
if (-not $idf) {
    $ascii = [System.Text.Encoding]::ASCII.GetString($boot)
    $m = [regex]::Match($ascii, 'v(\d+)\.(\d+)(\.\d+)?(-[0-9A-Za-z.\-]+)?')
    if ($m.Success) { $idf = $m.Value }
}
if (-not $idf) { Fail '引导程序里找不到 IDF 版本，无法确认它支持 otadata' }
$vm = [regex]::Match($idf, 'v(\d+)\.(\d+)')
if (-not $vm.Success -or [int]$vm.Groups[1].Value -lt 4) { Fail "引导程序 IDF 版本 $idf 太旧（要求 v4 及以上）" }
Ok "引导程序 IDF 版本 $idf（支持 otadata；otadata 为空时从 factory 启动）"

# ---- 5. 新分区表内容 ----
if (-not (Same-Bytes $new $old 128)) { Fail '新分区表的前 4 项和旧表不同：原有分区不许动' }
$entries = Parse-Table $new
if ($entries.Count -ne $Expected.Count) { Fail "新分区表有 $($entries.Count) 项，设计是 $($Expected.Count) 项" }
for ($i = 0; $i -lt $Expected.Count; $i++) {
    $e = $Expected[$i]; $g = $entries[$i]
    for ($k = 0; $k -lt 5; $k++) {
        if ("$($g[$k])" -ne "$($e[$k])") { Fail "新分区表第 $($i + 1) 项是 $($g -join ',')，设计是 $($e -join ',')" }
    }
}
Ok '新分区表 = 旧的 4 项 + otadata / ota_0 / ota_1 / coredump（设计第 3 节）'

# ---- 6. 新固件 ----
if (-not (Test-Path $Image)) { Fail "固件不存在：$Image（先构建）" }
$imageSize = (Get-Item $Image).Length
if ((Get-Content $Image -Encoding Byte -TotalCount 1)[0] -ne 0xE9) { Fail '固件不是以 0xE9 开头' }
if ($imageSize -gt $FactoryLen) { Fail "固件 $imageSize 字节，超过 factory 的 4 MB" }
if ($imageSize -gt $OtaMax) { Write-Output "MIGRATE: 警告 - 固件 $imageSize 字节，超过 OTA 槽位的 3 MB，以后不能用 Wi-Fi 升级" }
Ok "新固件 $Image（$imageSize 字节）"

if (-not $Write) {
    Write-Output 'MIGRATE: 只读检查全部通过，什么都没写。'
    Write-Output "MIGRATE: 确认后加 -Write：备份 0x8000 页和 factory，写新表到 $(Hex $TableAddr)、新固件到 $(Hex $FactoryAddr)，再读回校验。"
    exit 0
}

# ---- 7. 备份 ----
$backupDir = Join-Path $root 'backups'
New-Item -ItemType Directory -Force $backupDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$bTable = Join-Path $backupDir "ptable_page_$stamp.bin"
$bFactory = Join-Path $backupDir "factory_$stamp.bin"
Esptool --after no-reset read-flash (Hex $TableAddr) 0x1000 $bTable
if ($LASTEXITCODE -ne 0 -or (Get-Item $bTable).Length -ne 0x1000) { Fail '备份 0x8000 页失败' }
Esptool --after no-reset read-flash (Hex $FactoryAddr) (Hex $FactoryLen) $bFactory
if ($LASTEXITCODE -ne 0 -or (Get-Item $bFactory).Length -ne $FactoryLen) { Fail '备份 factory 失败' }
Write-Output "MIGRATE: 已备份 $bTable 和 $bFactory"

# ---- 8. 写入（只有 0x8000 和 0x10000）----
Write-Output "MIGRATE: 写新分区表到 $(Hex $TableAddr)，新固件到 $(Hex $FactoryAddr)"
Esptool --after no-reset write-flash (Hex $TableAddr) $Table (Hex $FactoryAddr) $Image
if ($LASTEXITCODE -ne 0) { Fail "写入失败。不要重启设备，保留现场；备份在 $bTable（0x8000 页）和 $bFactory（factory）" }

# ---- 9. 读回 ----
$back = Join-Path $temp 'table_after.bin'
Esptool --after no-reset read-flash (Hex $TableAddr) (Hex $TableLen) $back
if ($LASTEXITCODE -ne 0) { Fail '读回分区表失败' }
if (-not (Same-Bytes ([System.IO.File]::ReadAllBytes($back)) $new $TableLen)) { Fail '读回的分区表和新表不一致！不要重启，保留现场' }
Ok '读回的分区表与新表逐字节相同'
Esptool --after hard-reset chip-id | Out-Null
Write-Output 'MIGRATE: 迁移完成，设备已复位，从 factory 启动。'
exit 0
