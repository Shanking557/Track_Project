param([switch]$ValidateOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'file-hash.ps1')
$root = Split-Path $PSScriptRoot -Parent
$dslite = 'D:\Ti\ccs2051\ccs\ccs_base\DebugServer\bin\DSLite.exe'
$config = Join-Path $root 'Track\targetConfigs\MSPM0G3507.ccxml'
if (!(Test-Path -LiteralPath $config)) { throw 'MSPM0G3507 target configuration is missing.' }
$manifest = Join-Path $root '.build\firmware.json'
if (!(Test-Path -LiteralPath $dslite)) { throw 'DSLite not found. Update tools/flash.ps1 for this computer.' }
if (!(Test-Path -LiteralPath $manifest)) { throw 'Run the Track build task first.' }
$record = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
if (!$record.path -or !(Test-Path -LiteralPath $record.path)) { throw 'No successful build available. Run the Track build task first.' }
if ((Get-FirmwareSha256 -Path $record.path) -ne $record.sha256) { throw 'Firmware changed since build. Build again before downloading.' }
$firmwarePath = [IO.Path]::GetFullPath($record.path)
$debugPath = [IO.Path]::GetFullPath((Join-Path $root 'Track\Debug')) + '\'
if (!$firmwarePath.StartsWith($debugPath, [StringComparison]::OrdinalIgnoreCase)) { throw 'Firmware is outside this project.' }
$firmwareTime = (Get-Item -LiteralPath $firmwarePath).LastWriteTimeUtc
$newer = Get-ChildItem (Join-Path $root 'Track'), (Join-Path $root 'freertos_builds_LP_MSPM0G3507_release_ticlang') -File -Recurse -Force |
    Where-Object { $_.FullName -notmatch '\\(Debug|Release|\.settings|\.clangd)\\' -and ($_.Extension -in @('.c','.h','.cmd','.syscfg') -or $_.Name -in @('.cproject','.project')) -and $_.LastWriteTimeUtc -gt $firmwareTime }
if ($newer) { throw 'Source or project configuration is newer than the firmware. Build again.' }
if ($ValidateOnly) {
    Write-Host "Download configuration OK: $firmwarePath"
    Write-Host 'Validation only. No connection to the board was attempted.'
    exit 0
}
Write-Host 'Downloading via XDS110. End any CCS debug session before running this task.'
Write-Host "Firmware: $firmwarePath"
& $dslite load "--config=$config" '--core=0' '--timeout=60' $firmwarePath
if ($LASTEXITCODE -ne 0) { throw 'Download failed. Check board power, XDS110 connection, and whether CCS is holding the probe.' }
Write-Host 'Download completed. Target left running.'
