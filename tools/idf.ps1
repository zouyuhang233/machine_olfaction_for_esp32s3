[CmdletBinding()]
param(
    [ValidateSet('build', 'flash', 'monitor', 'clean', 'fullclean')]
    [string]$Action = 'build',
    [string]$Port = 'COM12'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root 'machine_olfaction_system'
$idfPath = 'C:\Espressif\frameworks\esp-idf-v5.1.2'
$python = 'C:\Espressif\python_env\idf5.1_py3.11_env\Scripts\python.exe'
$idfPy = Join-Path $idfPath 'tools\idf.py'

if (-not (Test-Path -LiteralPath $project)) {
    throw "Project directory not found: $project"
}
if (-not (Test-Path -LiteralPath $idfPy)) {
    throw "ESP-IDF not found: $idfPy"
}
if (-not (Test-Path -LiteralPath $python)) {
    throw "ESP-IDF Python not found: $python"
}

$idfArgs = switch ($Action) {
    'build'     { 'build' }
    'flash'     { "-p $Port flash" }
    'monitor'   { "-p $Port monitor" }
    'clean'     { 'clean' }
    'fullclean' { 'fullclean' }
}

# Keep the batch environment setup isolated here. Do not copy this wrapper
# into ad-hoc commands and do not mix PowerShell syntax inside it.
$command = "set PROCESSOR_ARCHITECTURE=AMD64&& set IDF_TOOLS_PATH=C:\Espressif&& set IDF_PATH=$idfPath&& call $idfPath\export.bat >nul && $python $idfPy $idfArgs"

Write-Host "ESP-IDF action: $Action" -ForegroundColor Cyan
Write-Host "Project: $project" -ForegroundColor DarkGray

Push-Location -LiteralPath $project
try {
    & cmd.exe /d /s /c $command
    $exitCode = $LASTEXITCODE
}
finally {
    Pop-Location
}

if ($exitCode -ne 0) {
    Write-Host "ESP-IDF action failed with exit code $exitCode." -ForegroundColor Red
    exit $exitCode
}

Write-Host "ESP-IDF action completed successfully." -ForegroundColor Green
exit 0
