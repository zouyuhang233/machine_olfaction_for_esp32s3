[CmdletBinding()]
param(
    [string]$Base = ''
)

$ErrorActionPreference = 'Stop'

$gitArgs = @('diff', '--check')
if ($Base) {
    $gitArgs += $Base
}

$output = & git @gitArgs 2>&1
$exitCode = $LASTEXITCODE

if ($exitCode -eq 0) {
    Write-Host 'git diff --check: clean' -ForegroundColor Green
    exit 0
}

$fatal = $output | Where-Object { $_ -match '^(fatal|error):' }
if ($fatal) {
    $output | Out-String | Write-Host
    Write-Host "git diff --check failed with exit code $exitCode" -ForegroundColor Red
    exit $exitCode
}

Write-Host "git diff --check: whitespace findings only (exit $exitCode, non-fatal)" -ForegroundColor Yellow
$output | Select-Object -First 80
if ($output.Count -gt 80) {
    Write-Host "... $($output.Count - 80) more whitespace findings"
}
exit 0
