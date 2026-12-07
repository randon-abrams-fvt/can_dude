$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$testRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("can-dude-scripts-" + [guid]::NewGuid())
$global:CanDudeScriptTest = @{
    Calls = [System.Collections.Generic.List[object]]::new()
    ExitCode = 0
}

function global:cmake {
    $global:CanDudeScriptTest.Calls.Add(@{
        Arguments = $args -join ' '
        Location = (Get-Location).Path
    })
    $global:LASTEXITCODE = $global:CanDudeScriptTest.ExitCode
}

function Assert-True($condition, $message) {
    if (-not $condition) {
        throw $message
    }
}

function Assert-Fails($action, $expected) {
    try {
        & $action
    }
    catch {
        Assert-True ($_.Exception.Message -like "*$expected*") "Unexpected error: $_"
        return
    }
    throw "Expected failure containing: $expected"
}

New-Item -ItemType Directory -Path $testRoot | Out-Null
foreach ($name in @('config.ps1', 'build.ps1', 'clean.ps1')) {
    Copy-Item -LiteralPath (Join-Path $repository $name) -Destination $testRoot
}
$outside = Join-Path $testRoot 'outside'
New-Item -ItemType Directory -Path $outside | Out-Null
Push-Location -LiteralPath $outside
try {
    $config = Join-Path $testRoot 'config.ps1'
    $build = Join-Path $testRoot 'build.ps1'
    $clean = Join-Path $testRoot 'clean.ps1'
    & $config
    & $config -Debug
    & $config -Release
    $calls = $global:CanDudeScriptTest.Calls
    Assert-True ($calls[0].Arguments -eq '--preset windows-debug') 'Default config must select Debug'
    Assert-True ($calls[1].Arguments -eq '--preset windows-debug') '-Debug config must select Debug'
    Assert-True ($calls[2].Arguments -eq '--preset windows-release') '-Release config must select Release'
    foreach ($call in $calls) {
        Assert-True ($call.Location -eq $testRoot) 'CMake must run in the script directory'
    }
    Assert-True ((Get-Location).Path -eq $outside) 'Config must restore the caller directory'
    Assert-Fails { & $config -Debug -Release } 'either'
    Assert-Fails { & $config -Unknown } 'Unknown arguments'
    Assert-Fails { & $build } 'not configured'
    & $clean
    Assert-True ($calls.Count -eq 3) 'Unconfigured build/clean must not invoke CMake'

    $buildDirectory = Join-Path $testRoot 'build/windows'
    New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null
    $cache = Join-Path $buildDirectory 'CMakeCache.txt'
    New-Item -ItemType File -Path $cache | Out-Null
    & $build
    & $build -Debug
    & $build -Release
    Assert-True ($calls[3].Arguments -eq '--build --preset windows-debug --parallel 2') 'Default build must select Debug'
    Assert-True ($calls[4].Arguments -eq '--build --preset windows-debug --parallel 2') '-Debug build must select Debug'
    Assert-True ($calls[5].Arguments -eq '--build --preset windows-release --parallel 2') '-Release build must select Release'
    Assert-Fails { & $build -Debug -Release } 'either'
    Assert-Fails { & $build -Unknown } 'Unknown arguments'
    & $clean
    Assert-True ($calls[6].Arguments -eq '--build --preset windows-debug --target clean') 'Clean must clean Debug'
    Assert-True ($calls[7].Arguments -eq '--build --preset windows-release --target clean') 'Clean must clean Release'
    Assert-True (Test-Path -LiteralPath $cache) 'Clean must retain the cache'

    $global:CanDudeScriptTest.ExitCode = 17
    Assert-Fails { & $config -Release } 'exit code 17'
    Assert-Fails { & $build -Release } 'exit code 17'
    $beforeClean = $calls.Count
    Assert-Fails { & $clean } 'exit code 17'
    Assert-True ($calls.Count -eq ($beforeClean + 1)) 'Clean must stop on its first failure'
    Assert-True ((Get-Location).Path -eq $outside) 'Scripts must restore location after failures'
    Write-Host 'PowerShell build script tests passed.'
}
finally {
    Pop-Location
    Remove-Item -LiteralPath $testRoot -Recurse -Force
    Remove-Item Function:\cmake
    Remove-Variable CanDudeScriptTest -Scope Global
}
