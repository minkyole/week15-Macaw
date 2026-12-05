param(
    [Parameter(Mandatory = $true)][string]$RuntimeDirectory,
    [Parameter(Mandatory = $true)][string]$WorkspaceRoot,
    [Parameter(Mandatory = $true)][string]$Configuration
)
$ErrorActionPreference = 'Stop'
$GamepadRuntimePath = [IO.Path]::GetFullPath($RuntimeDirectory)
$GamepadInstalledPath = Join-Path ([IO.Path]::GetFullPath($WorkspaceRoot)) 'vcpkg_installed/x64-windows'
$GamepadBinPath = if ($Configuration.EndsWith('Debug')) { Join-Path $GamepadInstalledPath 'debug/bin' } else { Join-Path $GamepadInstalledPath 'bin' }
$GamepadDllPath = Join-Path $GamepadBinPath 'SDL3.dll'
if (-not (Test-Path -LiteralPath $GamepadDllPath -PathType Leaf)) { throw "SDL3 runtime is missing. Run vcpkg install: $GamepadDllPath" }
New-Item -ItemType Directory -Path $GamepadRuntimePath -Force | Out-Null
Copy-Item -LiteralPath $GamepadDllPath -Destination $GamepadRuntimePath -Force
$GamepadLicensePath = Join-Path $GamepadRuntimePath 'ThirdPartyLicenses/SDL3'
New-Item -ItemType Directory -Path $GamepadLicensePath -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $GamepadInstalledPath 'share/sdl3/copyright') -Destination $GamepadLicensePath -Force
