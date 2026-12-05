param([string]$WorkspaceRoot = (Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference = 'Stop'
$PadRoot = [IO.Path]::GetFullPath($WorkspaceRoot)
$PadOutput = Join-Path $PadRoot 'Intermediate/GamepadLuaTests'
New-Item -ItemType Directory -Path $PadOutput -Force | Out-Null
$PadVsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$PadVsRoot = & $PadVsWhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $PadVsRoot) { throw 'Visual Studio C++ tools were not found.' }
$PadCompilerFlags = "/nologo /std:c++20 /EHsc /MD /bigobj /utf-8 /DSOL_ALL_SAFETIES_ON=1 /I`"$PadRoot\Source\Core\Public`" /I`"$PadRoot\Intermediate\Core\Generated`" /I`"$PadRoot\Source\Engine\Private`" /I`"$PadRoot\vcpkg_installed\x64-windows\include`" /I`"$PadRoot\vcpkg_installed\x64-windows\include\luajit`""
$PadCommand = @"
@echo off
call "$PadVsRoot\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl.exe $PadCompilerFlags /c "$PadRoot\Source\Engine\Private\Input\FGamepadLuaBindings.cpp" /Fo:"$PadOutput\Bindings.obj"
if errorlevel 1 exit /b 1
cl.exe $PadCompilerFlags "$PadRoot\Tests\GamepadLuaTests.cpp" /Fo:"$PadOutput\Tests.obj" /Fe:"$PadOutput\GamepadLuaTests.exe" /link /LTCG "$PadOutput\Bindings.obj" "$PadRoot\Binaries\Release\Core.lib" /LIBPATH:"$PadRoot\vcpkg_installed\x64-windows\lib" lua51.lib
exit /b %errorlevel%
"@
$PadCommandPath = Join-Path $PadOutput 'Build.cmd'
[IO.File]::WriteAllText($PadCommandPath,$PadCommand,[Text.UTF8Encoding]::new($false))
& $env:ComSpec /d /c $PadCommandPath
if ($LASTEXITCODE -ne 0) { throw 'Gamepad Lua binding tests compilation failed.' }
Copy-Item -LiteralPath (Join-Path $PadRoot 'vcpkg_installed/x64-windows/bin/lua51.dll') -Destination $PadOutput -Force
& (Join-Path $PadOutput 'GamepadLuaTests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Gamepad Lua binding tests failed.' }
