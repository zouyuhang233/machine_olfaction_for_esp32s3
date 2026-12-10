param(
    [string]$OutputPath = (Join-Path ([Environment]::GetFolderPath('Desktop')) 'MSF-TM_FFE_调试台_白底.exe')
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$distRoot = Join-Path $projectRoot 'dist\OlfactionBleDebug'
$stageRoot = Join-Path $projectRoot 'build-standalone\payload'
$zipPath = Join-Path $projectRoot 'build-standalone\payload.zip'
$sourcePath = Join-Path $PSScriptRoot 'StandaloneLauncher.cs'
$iconPath = Join-Path $projectRoot 'assets\app.ico'
$cscPath = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe'

function Assert-WithinProject([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path)
    $root = [IO.Path]::GetFullPath($projectRoot) + [IO.Path]::DirectorySeparatorChar
    if (-not $full.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to modify path outside project: $full"
    }
}

if (-not (Test-Path -LiteralPath $distRoot)) { throw "Deployment directory not found: $distRoot" }
if (-not (Test-Path -LiteralPath $cscPath)) { throw "C# compiler not found: $cscPath" }
if (-not (Test-Path -LiteralPath $iconPath)) { throw "Application icon not found: $iconPath" }

Assert-WithinProject $stageRoot
Assert-WithinProject $zipPath

$buildRoot = Split-Path $stageRoot -Parent
if (Test-Path -LiteralPath $buildRoot) {
    Remove-Item -LiteralPath $buildRoot -Recurse -Force
}
New-Item -ItemType Directory -Path $stageRoot -Force | Out-Null

Get-ChildItem -LiteralPath $distRoot -Force | Where-Object { $_.Name -ne 'vc_redist.x64.exe' } | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $stageRoot -Recurse -Force
}

$crtRoot = Get-ChildItem 'D:\Program Files\Microsoft Visual Studio\18\Community\VC\Redist\MSVC' -Directory |
    Where-Object { $_.Name -match '^\d+\.' } |
    Sort-Object Name -Descending |
    Select-Object -First 1
$crtPath = Get-ChildItem $crtRoot.FullName -Recurse -Filter 'vcruntime140.dll' |
    Where-Object { $_.FullName -match '\\x64\\Microsoft\.VC\d+\.CRT\\vcruntime140\.dll$' } |
    Select-Object -First 1
if (-not $crtPath) { throw 'x64 MSVC runtime directory not found.' }
$crtDir = $crtPath.Directory.FullName
Get-ChildItem -LiteralPath $crtDir -Filter '*.dll' -File | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $stageRoot -Force
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory(
    $stageRoot,
    $zipPath,
    [IO.Compression.CompressionLevel]::Optimal,
    $false)

$outDir = Split-Path $OutputPath -Parent
if ($outDir) { New-Item -ItemType Directory -Path $outDir -Force | Out-Null }

$cscArgs = @(
    '/nologo',
    '/target:winexe',
    '/platform:x64',
    '/optimize+',
    "/win32icon:$iconPath",
    "/resource:$zipPath,payload.zip",
    '/reference:System.dll',
    '/reference:System.Core.dll',
    '/reference:System.Windows.Forms.dll',
    '/reference:System.IO.Compression.dll',
    '/reference:System.IO.Compression.FileSystem.dll',
    "/out:$OutputPath",
    $sourcePath
)
& $cscPath @cscArgs

if ($LASTEXITCODE -ne 0) { throw "Single-file launcher compilation failed with exit code $LASTEXITCODE." }
if (-not (Test-Path -LiteralPath $OutputPath)) { throw "Output executable was not created: $OutputPath" }

$sizeMB = [Math]::Round((Get-Item -LiteralPath $OutputPath).Length / 1MB, 2)
Write-Host "Single-file executable created: $OutputPath ($sizeMB MB)"



