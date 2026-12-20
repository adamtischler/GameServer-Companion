<#
.SYNOPSIS
  Build GameServer Companion (Moonlight) for x64 and optionally run it.

.DESCRIPTION
    powershell -ExecutionPolicy Bypass -File dev\build.ps1 -Run          # incremental build, then start Moonlight.exe
    powershell -ExecutionPolicy Bypass -File dev\build.ps1               # incremental build only
    powershell -ExecutionPolicy Bypass -File dev\build.ps1 -Reconfigure  # rerun qmake (after editing a .pro/.pri, adding files)
    powershell -ExecutionPolicy Bypass -File dev\build.ps1 -Redeploy     # recopy Qt + third-party DLLs into the run folder
    powershell -ExecutionPolicy Bypass -File dev\build.ps1 -Clean -Run   # wipe build\dev-x64 and build from scratch

  Release build with debug info (RelWithDebInfo): optimized like the shipped build, but with PDBs, so a debugger works.
  No LTCG, so incremental links stay fast. Output: build\dev-x64\run\Moonlight.exe (build\ is git-ignored).

  Needs (see DEV.md): VS 2022 Build Tools (MSVC x64 + Windows SDK), Qt 6.11.1 msvc2022_64 at C:\Qt (override with
  $env:MOONLIGHT_QT), and the prebuilt deps in libs\windows (setup-deps.ps1).
#>
param([switch]$Run, [switch]$Reconfigure, [switch]$Redeploy, [switch]$Clean)
$ErrorActionPreference = 'Stop'

$Root     = Split-Path -Parent $PSScriptRoot
$QtDir    = if ($env:MOONLIGHT_QT) { $env:MOONLIGHT_QT } else { 'C:\Qt\6.11.1\msvc2022_64' }
$BuildDir = Join-Path $Root 'build\dev-x64'
$RunDir   = Join-Path $BuildDir 'run'
$Exe      = Join-Path $RunDir 'Moonlight.exe'

foreach ($p in @("$QtDir\bin\qmake.exe", "$Root\libs\windows\lib\x64\SDL2.dll", "$Root\app\SDL_GameControllerDB\gamecontrollerdb.txt")) {
    if (-not (Test-Path $p)) { throw "Missing $p (see DEV.md: Qt, setup-deps.ps1, git submodule update --init --recursive)" }
}
$VsPath = & "$Root\scripts\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VsPath) { throw 'No Visual Studio / Build Tools with the C++ x64 tools found (see DEV.md).' }
$VcVars = Join-Path $VsPath 'VC\Auxiliary\Build\vcvarsall.bat'

# The exe (and its DLLs) are locked while it runs: stop only the copy that runs from our run folder.
Get-Process Moonlight -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $Exe } | ForEach-Object {
    Write-Host "Stopping running dev Moonlight (pid $($_.Id))" -ForegroundColor Yellow
    $_ | Stop-Process -Force; $_.WaitForExit(5000) | Out-Null
}

if ($Clean -and (Test-Path $BuildDir)) { Remove-Item $BuildDir -Recurse -Force }
New-Item -ItemType Directory -Force $BuildDir | Out-Null

# One cmd.exe session: MSVC environment + Qt on PATH, then qmake (first time / -Reconfigure) and jom.
$steps = @("call `"$VcVars`" x64 >nul", "set `"PATH=$QtDir\bin;%PATH%`"", "cd /d `"$BuildDir`"")
if ($Reconfigure -or -not (Test-Path (Join-Path $BuildDir 'Makefile'))) {
    $steps += "qmake.exe -r `"$Root\moonlight-qt.pro`" CONFIG+=force_debug_info"
}
$steps += "`"$Root\scripts\jom.exe`" release"
$cmdFile = Join-Path $BuildDir 'dev-build.cmd'   # a file avoids PowerShell 5.1's native-argument quoting problems
Set-Content -Path $cmdFile -Encoding Ascii -Value ("@echo off`r`n" + ($steps -join " || exit /b`r`n") + "`r`nexit /b %ERRORLEVEL%")
$started = Get-Date
& cmd.exe /d /c $cmdFile
$code = $LASTEXITCODE
Write-Host ("Build {0} in {1:n0} s." -f $(if ($code -eq 0) { 'succeeded' } else { 'FAILED' }), ((Get-Date) - $started).TotalSeconds) `
    -ForegroundColor $(if ($code -eq 0) { 'Green' } else { 'Red' })
if ($code -ne 0) { exit $code }

# Stage a runnable folder (the same layout scripts\build-arch.bat deploys, minus the installer bits).
$Built = Join-Path $BuildDir 'app\release\Moonlight.exe'
$firstDeploy = -not (Test-Path (Join-Path $RunDir 'Qt6Core.dll'))
New-Item -ItemType Directory -Force $RunDir | Out-Null
Copy-Item $Built, ($Built -replace '\.exe$', '.pdb') $RunDir -Force -ErrorAction SilentlyContinue
Copy-Item (Join-Path $BuildDir 'AntiHooking\release\AntiHooking.dll') $RunDir -Force
if ($firstDeploy -or $Redeploy) {
    Copy-Item "$Root\libs\windows\lib\x64\*.dll" $RunDir -Force
    Copy-Item "$Root\app\SDL_GameControllerDB\gamecontrollerdb.txt" $RunDir -Force
    & "$QtDir\bin\windeployqt.exe" --dir $RunDir --release --qmldir "$Root\app\gui" --no-opengl-sw --no-compiler-runtime --no-sql `
        --no-system-d3d-compiler --no-system-dxc-compiler --skip-plugin-types qmltooling,generic --no-ffmpeg $Exe | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)" }
    Write-Host "Deployed Qt and third-party DLLs into $RunDir" -ForegroundColor Green
}

if ($Run) {
    Start-Process -FilePath $Exe -WorkingDirectory $RunDir
    Write-Host "Started $Exe" -ForegroundColor Green
}
