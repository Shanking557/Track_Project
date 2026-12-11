param([switch]$Rebuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'file-hash.ps1')
$root = Split-Path $PSScriptRoot -Parent
$ccs = 'D:\Ti\ccs2051\ccs'
$node = Join-Path $ccs 'tools\node\node.exe'
$plugin = Get-ChildItem (Join-Path $ccs 'eclipse\plugins') -Directory -Filter 'com.ti.ccs.apps_*' | Sort-Object Name -Descending | Select-Object -First 1
if (!$plugin -or !(Test-Path -LiteralPath $node)) { throw 'CCS command-line tools not found. Update tools/build.ps1 for this computer.' }
$launcher = Join-Path $plugin.FullName 'scripts\app-launcher.js'
$project = Join-Path $root 'Track'
$dependency = Join-Path $root 'freertos_builds_LP_MSPM0G3507_release_ticlang'
foreach ($directory in @($project, $dependency)) {
    if (!(Test-Path -LiteralPath (Join-Path $directory '.project'))) { throw "Missing CCS project: $directory" }
}
$stateDir = Join-Path $root '.build'
New-Item -ItemType Directory -Path $stateDir -Force | Out-Null
$manifest = Join-Path $stateDir 'firmware.json'
# A failed build must never leave a previously successful download selection.
[IO.File]::WriteAllText($manifest, '{}')
$logPath = Join-Path $stateDir 'build.log'
$buildType = if ($Rebuild) { 'full' } else { 'incremental' }
Write-Host "Building Track ($buildType) with CCS..."
& $node $launcher '-workspace' $root '-application' 'projectBuild' '-ccs.locations' $dependency $project '-ccs.autoImport' '-ccs.buildType' $buildType '-ccs.listErrors' 2>&1 | Tee-Object -FilePath $logPath
$exitCode = $LASTEXITCODE
$logText = [IO.File]::ReadAllText($logPath)
if ($exitCode -ne 0 -or $logText -notmatch '0 out of [1-9][0-9]* projects have errors' -or $logText -match '(?m)^\s*(Error:|!ERROR)') {
    throw "CCS build failed or no project was built. See $logPath"
}
# CCS can retain the old template project name in its workspace metadata.
# Select only ELF outputs inside this application's own Debug directory.
$firmware = Get-ChildItem (Join-Path $project 'Debug') -File -Filter '*.out' | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
if (!$firmware) { throw 'Build reported success but no application .out file was found.' }
$record = @{ path = $firmware.FullName; sha256 = (Get-FirmwareSha256 -Path $firmware.FullName) }
$record | ConvertTo-Json | Set-Content -LiteralPath $manifest -Encoding UTF8
Write-Host "Build OK. Firmware: $($firmware.FullName)"
