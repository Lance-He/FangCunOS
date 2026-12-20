# Shared by tools\idf.ps1 and tools\flash_app.ps1: activate ESP-IDF v6.1 in this
# PowerShell process. Dot-source it; do not run it directly.
#
# The official drivers require ESP-IDF v6.1. Pinning the install here keeps a
# different default IDF on the machine (IDF_PATH etc.) from leaking in.
# Override with FANGCUN_IDF_PATH / FANGCUN_IDF_TOOLS_PATH / FANGCUN_PYTHON_DIR.
#
# ESP-IDF refuses to run under MSYS / Git Bash, so MSYSTEM is dropped as well.

function Get-FangcunSetting($name, $default) {
    $v = [Environment]::GetEnvironmentVariable($name)
    if ($v) { return $v }
    return $default
}

$fangcunosIdfPath   = Get-FangcunSetting 'FANGCUN_IDF_PATH'       'D:\ESP32-Tool\esp-idf-v6.1'
$fangcunosToolsPath = Get-FangcunSetting 'FANGCUN_IDF_TOOLS_PATH' 'D:\ESP32-Tool\.espressif-v6.1'
$fangcunosPythonDir = Get-FangcunSetting 'FANGCUN_PYTHON_DIR'     "$env:LOCALAPPDATA\Programs\Python\Python310"

if (-not (Test-Path "$fangcunosIdfPath\tools\idf.py")) { throw "ESP-IDF v6.1 not found at $fangcunosIdfPath" }

foreach ($n in 'MSYSTEM', 'IDF_PYTHON_ENV_PATH', 'ESP_IDF_VERSION', 'IDF_DEACTIVATE_FILE_PATH') {
    Remove-Item "Env:$n" -ErrorAction SilentlyContinue
}
$env:IDF_PATH = $fangcunosIdfPath
$env:IDF_TOOLS_PATH = $fangcunosToolsPath
$env:PYTHONUTF8 = '1'
# export.ps1 locates the IDF Python environment through the `python` on PATH.
$env:PATH = "$fangcunosPythonDir;$env:PATH"

$ErrorActionPreference = 'Continue'
. "$fangcunosIdfPath\export.ps1" | Out-Null

$fangcunosIdfVersion = (& idf.py --version) 2>&1 | Select-Object -Last 1
if ("$fangcunosIdfVersion" -notmatch 'v6\.1') { throw "expected ESP-IDF v6.1, got: $fangcunosIdfVersion" }
