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
Get-Command cmake -ErrorAction Stop | Out-Null
Push-Location -LiteralPath $PSScriptRoot
try {
    & cmake --preset $preset
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configuration failed (exit code $LASTEXITCODE)."
    }
}
finally {
    Pop-Location
}
