# Create (or refresh) a Desktop shortcut to the portable FCLink build. No installer involved.
#   powershell -ExecutionPolicy Bypass -File tools\make_shortcut.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe  = Join-Path $root 'src-tauri\target\release\fclink.exe'
$ico  = Join-Path $root 'src-tauri\icons\icon.ico'
if (-not (Test-Path $exe)) { Write-Output "SHORTCUT: $exe not found; run 'npm run tauri:build:gnu' first"; exit 1 }
$name = [string][char]0x65B9 + [char]0x5BF8   # "方寸" (written as code points: PowerShell 5.1 reads BOM-less scripts as ANSI)
$lnk = Join-Path ([Environment]::GetFolderPath('Desktop')) "$name.lnk"
$s = (New-Object -ComObject WScript.Shell).CreateShortcut($lnk)
$s.TargetPath = $exe
$s.WorkingDirectory = Split-Path -Parent $exe
$s.IconLocation = "$ico,0"
$s.Description = $name
$s.Save()
Write-Output "SHORTCUT: $lnk -> $exe"
