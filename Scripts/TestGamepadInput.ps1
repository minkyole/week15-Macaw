param([string]$WorkspaceRoot = (Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference = 'Stop'
$GamepadRoot = [IO.Path]::GetFullPath($WorkspaceRoot)
$GamepadTestDirectory = Join-Path $GamepadRoot 'Intermediate/GamepadTests'
$GamepadVsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$GamepadVsRoot = & $GamepadVsWhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $GamepadVsRoot) { throw 'Visual Studio C++ tools were not found.' }
New-Item -ItemType Directory -Path $GamepadTestDirectory -Force | Out-Null
$GamepadCommand = @"
@echo off
call "$GamepadVsRoot\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++20 /EHsc /MD /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"$GamepadRoot\Source\Core\Public" /I"$GamepadRoot\Intermediate\Core\Generated" /I"$GamepadRoot\Source\Platform\Public" /I"$GamepadRoot\Source\Platform\Private" /I"$GamepadRoot\vcpkg_installed\x64-windows\include" "$GamepadRoot\Tests\GamepadInputTests.cpp" /Fe:"$GamepadTestDirectory\GamepadInputTests.exe" /Fo:"$GamepadTestDirectory\GamepadInputTests.obj" /link /LTCG "$GamepadRoot\Binaries\Release\Core.lib" "$GamepadRoot\Binaries\Release\Platform.lib" /LIBPATH:"$GamepadRoot\vcpkg_installed\x64-windows\lib" SDL3.lib user32.lib gdi32.lib dwmapi.lib ole32.lib
exit /b %errorlevel%
"@
$GamepadCommandPath = Join-Path $GamepadTestDirectory 'BuildGamepadTests.cmd'
[IO.File]::WriteAllText($GamepadCommandPath, $GamepadCommand, [Text.UTF8Encoding]::new($false))
& $env:ComSpec /d /c $GamepadCommandPath
if ($LASTEXITCODE -ne 0) { throw "Gamepad tests compilation failed: $LASTEXITCODE" }
Copy-Item -LiteralPath (Join-Path $GamepadRoot 'vcpkg_installed/x64-windows/bin/SDL3.dll') -Destination $GamepadTestDirectory -Force
& (Join-Path $GamepadTestDirectory 'GamepadInputTests.exe')
if ($LASTEXITCODE -ne 0) { throw "Gamepad tests failed: $LASTEXITCODE" }
