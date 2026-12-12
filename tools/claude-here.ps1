$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
Set-Location $RepoRoot
Write-Host "Working directory: $RepoRoot" -ForegroundColor Cyan
claude @args
