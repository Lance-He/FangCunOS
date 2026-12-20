# Create (or refresh) a Desktop shortcut to the portable PicoLink build. No installer involved.
#   powershell -ExecutionPolicy Bypass -File tools\make_shortcut.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe  = Join-Path $root 'src-tauri\target\release\picolink.exe'
$ico  = Join-Path $root 'src-tauri\icons\icon.ico'
if (-not (Test-Path $exe)) { Write-Output "SHORTCUT: $exe not found; run 'npm run tauri:build:gnu' first"; exit 1 }
$lnk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'PicoLink.lnk'
$s = (New-Object -ComObject WScript.Shell).CreateShortcut($lnk)
$s.TargetPath = $exe
$s.WorkingDirectory = Split-Path -Parent $exe
$s.IconLocation = "$ico,0"
$s.Description = 'PicoLink'
$s.Save()
Write-Output "SHORTCUT: $lnk -> $exe"
