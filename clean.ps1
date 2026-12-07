$ErrorActionPreference = 'Stop'
$cache = Join-Path $PSScriptRoot 'build/windows/CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) {
    Write-Host 'No configured Windows build to clean.'
    return
}

Get-Command cmake -ErrorAction Stop | Out-Null
Push-Location -LiteralPath $PSScriptRoot
try {
    foreach ($preset in @('windows-debug', 'windows-release')) {
        & cmake --build --preset $preset --target clean
        if ($LASTEXITCODE -ne 0) {
            throw "CMake clean failed for $preset (exit code $LASTEXITCODE)."
        }
    }
}
finally {
    Pop-Location
}
