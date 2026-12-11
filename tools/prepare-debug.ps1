$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
# Run in a child process: a build failure must stop debug launch.
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Build failed. Debug launch cancelled.' }
$manifest = Get-Content (Join-Path $root '.build\firmware.json') -Raw | ConvertFrom-Json
. (Join-Path $PSScriptRoot 'file-hash.ps1')
if (!$manifest.path -or (Get-FirmwareSha256 $manifest.path) -ne $manifest.sha256) { throw 'Firmware validation failed.' }
# Fixed path for launch.json, regardless of the CCS cached project name.
Copy-Item -LiteralPath $manifest.path -Destination (Join-Path $root '.build\Track-debug.out') -Force
Write-Host 'Debug symbols prepared. No connection to the board was attempted.'
