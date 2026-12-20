# Run idf.py from ESP-IDF v6.1 for this project.
#
#   powershell -ExecutionPolicy Bypass -File tools\idf.ps1 build
#   powershell -ExecutionPolicy Bypass -File tools\idf.ps1 -C spikes\hello_app build
#
# To put the firmware on a device use tools\flash_app.ps1, which writes the
# application partition only and checks the device first.

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_idf_env.ps1"

Set-Location (Split-Path -Parent $PSScriptRoot)   # fangcunos/
& idf.py @args
exit $LASTEXITCODE
