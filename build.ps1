param(
    [switch]$Debug,
    [switch]$Release
)

$ErrorActionPreference = 'Stop'
if ($args.Count -ne 0) {
    throw "Unknown arguments: $args. Use -Debug or -Release."
}
if ($Debug -and $Release) {
    throw 'Choose either -Debug or -Release, not both.'
}

$preset = if ($Release) { 'windows-release' } else { 'windows-debug' }
$cache = Join-Path $PSScriptRoot 'build/windows/CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) {
    throw "Build is not configured. Run .\config.ps1 first (use -Release for Release)."
}

Get-Command cmake -ErrorAction Stop | Out-Null
Push-Location -LiteralPath $PSScriptRoot
try {
    & cmake --build --preset $preset --parallel 2
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed (exit code $LASTEXITCODE)."
    }
}
finally {
    Pop-Location
}
