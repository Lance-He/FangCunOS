# Build every FangCunOS app of the SDK and package it for the TF card
# (M2 implementation spec in docs/03_design, section 7).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\build_apps.ps1 [-Only hello,crash] [-Clean]
#
# For each project under sdk\examples\* and sdk\tests\*:
#   1. idf.py build (ESP-IDF v6.1 through tools\_idf_env.ps1), output <app>\build\<name>.app.elf
#   2. sdk\tools\fc_check_syms.py: every import must be on components\fc_api\api_symbols.csv.
#      sdk\tests\bad_symbol is the exception: it must be REFUSED, naming esp_restart.
#   3. sdk\tools\fc_pack.py -> build\sdcard\FangCun\apps\<id>\ (manifest.json, app.elf, icon.g4; the icon is required)
# Copy build\sdcard\FangCun\apps\* to the card with tools\copy_apps.ps1.
#
# Nothing is flashed and no card is written here. Needs the FangCunOS firmware to have
# been built once (managed_components\espressif__elf_loader). Exit code 0 only if
# every app built, checked and packed as expected.

param(
    [string[]]$Only = @(),
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$fangcunos = Split-Path -Parent $PSScriptRoot
. "$PSScriptRoot\_idf_env.ps1"
$ErrorActionPreference = 'Continue'

# Host Python with Pillow (icons); the ESP-IDF venv python is not used for the SDK tools.
$hostPython = Join-Path $fangcunosPythonDir 'python.exe'
if (-not (Test-Path $hostPython)) { $hostPython = 'python' }

# App projects need no component downloads; keep the manager from writing lock files.
$env:IDF_COMPONENT_MANAGER = '0'

$out = Join-Path $fangcunos 'build\sdcard\FangCun\apps'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$apps = @()
$apps += Get-ChildItem -Directory (Join-Path $fangcunos 'sdk\examples')
$apps += Get-ChildItem -Directory (Join-Path $fangcunos 'sdk\tests')
if ($Only.Count -gt 0) { $apps = $apps | Where-Object { $Only -contains $_.Name } }

$failed = @()
foreach ($app in $apps) {
    $dir = $app.FullName
    $isBadSymbol = ($app.Name -eq 'bad_symbol')
    Write-Host "==== $($app.Name) ($dir)"
    if (-not (Test-Path (Join-Path $dir 'app.json'))) { Write-Host "skip: no app.json"; continue }
    $build = Join-Path $dir 'build'
    if ($Clean -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }

    & idf.py -C $dir -B $build build
    if ($LASTEXITCODE -ne 0) { Write-Host "FAIL  $($app.Name): build"; $failed += $app.Name; continue }

    $elf = Get-ChildItem -Path $build -Filter '*.app.elf' | Select-Object -First 1
    if ($null -eq $elf) { Write-Host "FAIL  $($app.Name): no *.app.elf"; $failed += $app.Name; continue }

    $check = & $hostPython (Join-Path $fangcunos 'sdk\tools\fc_check_syms.py') $elf.FullName 2>&1
    $checkCode = $LASTEXITCODE
    $check | ForEach-Object { Write-Host $_ }
    if ($isBadSymbol) {
        $named = ($check | Out-String) -match 'MISSING\s+esp_restart'
        if ($checkCode -ne 1 -or -not $named) {
            Write-Host "FAIL  $($app.Name): expected the symbol check to refuse esp_restart"
            $failed += $app.Name
            continue
        }
        Write-Host "ok    $($app.Name): refused as expected (esp_restart)"
    } elseif ($checkCode -ne 0) {
        Write-Host "FAIL  $($app.Name): symbols not on the list"
        $failed += $app.Name
        continue
    }

    & $hostPython (Join-Path $fangcunos 'sdk\tools\fc_pack.py') --app $dir --elf $elf.FullName --out $out
    if ($LASTEXITCODE -ne 0) { Write-Host "FAIL  $($app.Name): pack"; $failed += $app.Name; continue }
    # M2.1 spec 3: every packed app carries a 96 x 96 icon.g4 (4608 bytes).
    $appId = (Get-Content -Raw -Encoding UTF8 (Join-Path $dir 'app.json') | ConvertFrom-Json).id
    $g4 = Join-Path (Join-Path $out $appId) 'icon.g4'
    if (-not (Test-Path $g4) -or (Get-Item $g4).Length -ne 4608) {
        Write-Host "FAIL  $($app.Name): no 4608-byte icon.g4 in the package"
        $failed += $app.Name
        continue
    }
}

Write-Host ""
Write-Host "packed apps in ${out}:"
Get-ChildItem -Directory $out | ForEach-Object { Write-Host "  $($_.Name)" }
if ($failed.Count -gt 0) {
    Write-Host "FAILED: $($failed -join ', ')"
    exit 1
}
Write-Host "all $($apps.Count) apps built, checked and packed"
exit 0
