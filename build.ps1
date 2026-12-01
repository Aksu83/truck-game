param(
    [switch]$Test,
    [switch]$Run
)

$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    throw 'Install Visual Studio Build Tools with Desktop development with C++ (including a Windows SDK).'
}
$visualStudio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $visualStudio) {
    throw 'No Visual C++ toolchain found. Install the Desktop development with C++ workload and a Windows SDK.'
}
$vcvars = Join-Path $visualStudio 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++17 /EHsc /W4 /WX /O2 /DUNICODE /D_UNICODE'

Push-Location $output
try {
    & $env:ComSpec /d /c "call `"$vcvars`" >nul && cl $flags `"$PSScriptRoot\main.cpp`" /Fe:truck.exe /Fo:truck.obj user32.lib gdi32.lib /link /SUBSYSTEM:WINDOWS"
    if ($LASTEXITCODE -ne 0) { throw 'Game build failed.' }
    if ($Test) {
        & $env:ComSpec /d /c "call `"$vcvars`" >nul && cl $flags `"$PSScriptRoot\tests.cpp`" /Fe:truck-tests.exe /Fo:truck-tests.obj"
        if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }
        & '.\truck-tests.exe'
        if ($LASTEXITCODE -ne 0) { throw 'Movement and trailer checks failed.' }
        & $env:ComSpec /d /c "call `"$vcvars`" >nul && cl $flags `"$PSScriptRoot\yard_tests.cpp`" /Fe:yard-tests.exe /Fo:yard-tests.obj"
        if ($LASTEXITCODE -ne 0) { throw 'Yard test build failed.' }
        & '.\yard-tests.exe'
        if ($LASTEXITCODE -ne 0) { throw 'Yard generation and drivability checks failed.' }
    }
} finally {
    Pop-Location
}

Write-Host "Built: $output\truck.exe"
if ($Run) {
    Start-Process -FilePath (Join-Path $output 'truck.exe')
}
