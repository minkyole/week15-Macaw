[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$')][string]$Repository = 'wewe231223/crowdgame-server',
    [string]$Branch = 'main',
    [string]$InstallDirectory,
    [switch]$Stop
)

$ErrorActionPreference = 'Stop'
$LockName = 'Local\MacawCrowdGamePublisher'
$State = Join-Path $env:LOCALAPPDATA 'Macaw/ServerPublisher'
$GamePort = 7777
$GitHubFile = "https://api.github.com/repos/$Repository/contents/server.json"
$StopEventName = 'Local\MacawCrowdGamePublisherStop'

if ($Stop) {
    try {
        $Signal = [Threading.EventWaitHandle]::OpenExisting($StopEventName)
        try {
            $null = $Signal.Set()
        } finally {
            $Signal.Dispose()
        }
    } catch [Threading.WaitHandleCannotBeOpenedException] {
        Write-Host 'CrowdGame is not being published on this PC.'
        return
    }
    try {
        $StopLock = [Threading.Mutex]::OpenExisting($LockName)
        try {
            if (-not $StopLock.WaitOne([TimeSpan]::FromSeconds(55))) {
                throw 'CrowdGame is still shutting down. Check the publisher log and retry.'
            }
            $StopLock.ReleaseMutex()
        } catch [Threading.AbandonedMutexException] {
            $StopLock.ReleaseMutex()
        } finally {
            $StopLock.Dispose()
        }
    } catch [Threading.WaitHandleCannotBeOpenedException] {
    }
    Write-Host 'CrowdGame server and tunnel stopped.'
    return
}

if ($InstallDirectory) {
    $InstallDirectory = (Resolve-Path -LiteralPath $InstallDirectory).Path
    $Runtime = Join-Path $InstallDirectory 'ServerRuntime'
    $Project = Join-Path $InstallDirectory 'CrowdGame/CrowdGame.mproject'
} else {
    $Workspace = Split-Path -Parent $PSScriptRoot
    $Runtime = Join-Path $Workspace 'Binaries/Release/ServerRuntime'
    $Project = Join-Path $Workspace 'CrowdGame/CrowdGame.mproject'
}
$Executable = Join-Path $Runtime 'MacawServer.exe'
$ServerLog = Join-Path $State 'server.log'

function Open-ServerLog {
    $Share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
    [IO.StreamReader]::new([IO.File]::Open($ServerLog, [IO.FileMode]::Open, [IO.FileAccess]::Read, $Share))
}

function Write-ServerLog([IO.StreamReader]$Reader) {
    while ($null -ne ($Line = $Reader.ReadLine())) {
        Write-Host $Line
    }
}

function Test-PagesAddress([string]$Url, [string]$Endpoint, [long]$ExpiresAtUnix) {
    try {
        $Directory = Invoke-RestMethod -UseBasicParsing -Uri $Url -Headers @{ 'Cache-Control' = 'no-cache' } -TimeoutSec 3
        return $Directory.Endpoint -ceq $Endpoint -and [long]$Directory.ExpiresAtUnix -eq $ExpiresAtUnix -and $ExpiresAtUnix -gt [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
    } catch {
        return $false
    }
}

function Get-GitHubHeaders {
    $Token = $env:MACAW_GITHUB_TOKEN
    if (-not $Token) {
        $env:GIT_TERMINAL_PROMPT = '0'
        $env:GCM_INTERACTIVE = 'Never'
        $Credential = @('protocol=https', 'host=github.com', "path=$Repository.git", '') | git credential fill 2>$null |
            Where-Object { $_ -clike 'password=*' } | Select-Object -First 1
        if ($Credential) {
            $Token = $Credential.Substring(9)
        }
    }
    if (-not $Token) {
        throw 'Sign in to GitHub through Git Credential Manager or set MACAW_GITHUB_TOKEN for the Pages repository.'
    }
    @{
        Authorization = "Bearer $Token"
        Accept = 'application/vnd.github+json'
        'X-GitHub-Api-Version' = '2022-11-28'
    }
}

function Set-ServerAddress([string]$Endpoint, [long]$ExpiresAtUnix, [string]$PreviousEndpoint) {
    $Response = Invoke-RestMethod -UseBasicParsing -Uri "${GitHubFile}?ref=$([Uri]::EscapeDataString($Branch))" -Headers $Headers -TimeoutSec 12
    $Published = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($Response.content)) | ConvertFrom-Json
    if ($PreviousEndpoint -and $PreviousEndpoint -cne $Published.Endpoint) {
        return
    }
    if ($Endpoint -ceq $Published.Endpoint -and $ExpiresAtUnix -eq $Published.ExpiresAtUnix) {
        return
    }

    $Json = @{ Endpoint = $Endpoint; ExpiresAtUnix = $ExpiresAtUnix } | ConvertTo-Json -Compress
    $Update = @{
        message = 'Update the CrowdGame server address'
        content = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($Json))
        sha = $Response.sha
        branch = $Branch
    } | ConvertTo-Json -Compress
    $null = Invoke-RestMethod -UseBasicParsing -Uri $GitHubFile -Headers $Headers -Method Put -ContentType 'application/json' -Body $Update -TimeoutSec 12
}

function Get-LocalPort {
    $Listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
    try {
        $Listener.Start()
        $Listener.LocalEndpoint.Port
    } finally {
        $Listener.Stop()
    }
}

function Get-PinggyEndpoint([int]$DebuggerPort) {
    try {
        $TunnelList = Invoke-RestMethod -UseBasicParsing -Uri "http://127.0.0.1:$DebuggerPort/urls" -TimeoutSec 2
        foreach ($Url in $TunnelList.urls) {
            $TunnelUri = $null
            if ([Uri]::TryCreate($Url, [UriKind]::Absolute, [ref]$TunnelUri) -and $TunnelUri.Scheme -ceq 'tcp' -and $TunnelUri.Port -gt 0 -and $TunnelUri.Host -cmatch '^[A-Za-z0-9.-]+$') {
                return '{0}:{1}' -f $TunnelUri.Host, $TunnelUri.Port
            }
        }
    } catch {
        return
    }
}

function Stop-HostProcess([Diagnostics.Process]$Process) {
    if ($null -ne $Process) {
        if (-not $Process.HasExited) {
            $Process.Kill()
            $null = $Process.WaitForExit(5000)
        }
        $Process.Dispose()
    }
}

if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) {
    throw "MacawServer.exe is missing from $Runtime."
}
if (-not (Test-Path -LiteralPath $Project -PathType Leaf)) {
    throw "The game project is missing: $Project."
}
$ProjectSettings = Get-Content -LiteralPath $Project -Raw | ConvertFrom-Json
$PagesUrl = $ProjectSettings.MultiplayerServerDirectoryUrl

$Lock = [Threading.Mutex]::new($false, $LockName)
$OwnLock = $false
$Server = $null
$ServerLogReader = $null
$Signal = $null
$LastEndpoint = ''
$ExpiresAt = 0

try {
    try {
        $OwnLock = $Lock.WaitOne(0)
    } catch [Threading.AbandonedMutexException] {
        $OwnLock = $true
    }
    if (-not $OwnLock) {
        throw 'CrowdGame is already being published on this PC.'
    }

    $Signal = [Threading.EventWaitHandle]::new($false, [Threading.EventResetMode]::ManualReset, $StopEventName)
    $Headers = Get-GitHubHeaders
    $null = Invoke-RestMethod -UseBasicParsing -Uri "${GitHubFile}?ref=$([Uri]::EscapeDataString($Branch))" -Headers $Headers -TimeoutSec 12
    $Ssh = (Get-Command ssh.exe).Source
    $null = New-Item -Path $State -ItemType Directory -Force
    $Key = Join-Path $State 'pinggy_ed25519'
    if (-not (Test-Path -LiteralPath $Key -PathType Leaf)) {
        $Keygen = (Get-Command ssh-keygen.exe).Source
        $Process = Start-Process -FilePath $Keygen -ArgumentList ('-q -t ed25519 -N "" -f "{0}" -C "Macaw Pinggy"' -f $Key) -WindowStyle Hidden -Wait -PassThru
        if ($Process.ExitCode -ne 0) {
            throw 'Could not generate the Pinggy SSH key.'
        }
    }

    $KnownHosts = Join-Path $State 'pinggy_known_hosts'
    $PinggyHostKey = '[free.pinggy.io]:443 ssh-rsa AAAAB3NzaC1yc2EAAAADAQABAAACAQDF0YJigZJU62vn4rsKGRjIRTtMe/suc3d4YDe0iIvFzLMuaN78oxhWn9Uqefe1gN++dYVssspsgsvTXTTBcxxo3WoFeNr1z/+osJ45+Yxoa0pbaJdAwbr8CqjDa96r9/AhAXHoKncAByEOSiXfdWCXf84YC+Hu48/gZOqSZ3VqPz+nNGFByJcqYJ+jSELSqCNWVLWFxx7vH270Kymw2XkdOW47zzDNO7X4uByxHfaZMgI6phoaNglGizM0VNMQPL5GbspVGejFQE85QJbX3oF8vuCYnM+OMkwopHG+muh6Tro8+fm6G/fcmu34YJNbU3oaTdW1YPqvcKFX1AuIY9CA5lLZR9A1rOJ+fd4JEYaoTxwUN2ZPcrf7JEnvHmcV9hmupTSllJzLk4smDpl5PSknDm68/h/z/ZmaDlunGsHnn397fwCwS7sO9Q1yIuZ+Bri0td7+N2EK1mvM/qsnrSauOymcmqYVy6TLiejHdoVl8+lKqatkTxyFf/3MP8ylCKSoP0SJZratcU1n+0EciG+IjEzdPZ/1tuJZhBWqOUbYfUl+WgovH+J+AQKtoNzPP+fLtLNcmLEhx99N2y5l7A8IOlyy41Minq4N7V5X8Q7QHhEoocatNNn5JRYe/25P9aQelF0ItMD0PEmf8rIHWMqbwnwQ8pVVdDhE6mwhDskBIw=='
    [IO.File]::WriteAllText($KnownHosts, $PinggyHostKey + "`n", [Text.Encoding]::ASCII)
    $SshConfig = Join-Path $State 'pinggy_ssh_config'
    [IO.File]::WriteAllLines($SshConfig, @('Host free.pinggy.io', "    UserKnownHostsFile `"$($KnownHosts.Replace('\', '/'))`"", '    GlobalKnownHostsFile NUL'), [Text.UTF8Encoding]::new($false))

    $Server = Start-Process -FilePath $Executable -ArgumentList ('--project "{0}" --listen 127.0.0.1:{1}' -f $Project, $GamePort) -WorkingDirectory $Runtime -RedirectStandardError $ServerLog -RedirectStandardOutput (Join-Path $State 'server-output.log') -WindowStyle Hidden -PassThru
    $ServerLogReader = Open-ServerLog
    $ReadyBy = [DateTimeOffset]::UtcNow.AddSeconds(20)
    while ($true) {
        Write-ServerLog $ServerLogReader
        if (Select-String -LiteralPath $ServerLog -SimpleMatch "Room server listening on 127.0.0.1:$GamePort (TCP)" -Quiet) {
            break
        }
        if ($Server.HasExited -or [DateTimeOffset]::UtcNow -ge $ReadyBy) {
            throw "MacawServer failed to start. Check $ServerLog."
        }
        if ($Signal.WaitOne(250)) {
            return
        }
    }
    Write-Host "MacawServer is listening. Logs are in $State."

    $TunnelLog = Join-Path $State 'pinggy.log'
    while (-not $Server.HasExited -and -not $Signal.WaitOne(0)) {
        $Tunnel = $null
        $DebuggerPort = Get-LocalPort
        $StartedAt = [DateTimeOffset]::UtcNow
        $TunnelExpiry = $StartedAt.AddMinutes(60).ToUnixTimeSeconds()
        $Arguments = '-F "{0}" -4 -T -i "{1}" -o IdentitiesOnly=yes -o BatchMode=yes -o StrictHostKeyChecking=yes -o ExitOnForwardFailure=yes -o ConnectTimeout=8 -o ServerAliveInterval=15 -o ServerAliveCountMax=3 -p 443 -R 0:127.0.0.1:{2} -L 127.0.0.1:{3}:127.0.0.1:4300 tcp@free.pinggy.io' -f $SshConfig, $Key, $GamePort, $DebuggerPort
        try {
            $Tunnel = Start-Process -FilePath $Ssh -ArgumentList $Arguments -RedirectStandardError $TunnelLog -RedirectStandardOutput (Join-Path $State 'pinggy-output.log') -WindowStyle Hidden -PassThru
            $Endpoint = ''
            $NextPublish = $StartedAt
            $NextPagesCheck = [DateTimeOffset]::MaxValue
            $NextPagesNotice = [DateTimeOffset]::MaxValue
            while (-not $Server.HasExited -and -not $Tunnel.HasExited -and -not $Signal.WaitOne(0)) {
                Write-ServerLog $ServerLogReader
                $Now = [DateTimeOffset]::UtcNow
                if (-not $Endpoint) {
                    $Endpoint = Get-PinggyEndpoint $DebuggerPort
                    if (-not $Endpoint -and $Now -ge $StartedAt.AddSeconds(20)) {
                        break
                    }
                }
                if ($Endpoint -and ($Endpoint -cne $LastEndpoint -or $TunnelExpiry -ne $ExpiresAt) -and $Now -ge $NextPublish -and -not $Tunnel.HasExited) {
                    try {
                        Set-ServerAddress $Endpoint $TunnelExpiry
                        $LastEndpoint = $Endpoint
                        $ExpiresAt = $TunnelExpiry
                        Write-Host "[GitHub] Updated server.json to $Endpoint."
                        if ($PagesUrl) {
                            $NextPagesCheck = [DateTimeOffset]::UtcNow
                            $NextPagesNotice = $NextPagesCheck.AddSeconds(60)
                            Write-Host "[GitHub Pages] Waiting for deployment of $Endpoint."
                        }
                    } catch {
                        Write-Warning "GitHub could not update server.json. Retrying in 10 seconds. $($_.Exception.Message)"
                        $NextPublish = $Now.AddSeconds(10)
                    }
                }
                if ([DateTimeOffset]::UtcNow -ge $NextPagesCheck) {
                    if (Test-PagesAddress $PagesUrl $LastEndpoint $ExpiresAt) {
                        Write-Host "[GitHub Pages] Deployment complete. The public directory serves $LastEndpoint."
                        $NextPagesCheck = [DateTimeOffset]::MaxValue
                    } else {
                        $CheckedAt = [DateTimeOffset]::UtcNow
                        $NextPagesCheck = $CheckedAt.AddSeconds(10)
                        if ($CheckedAt -ge $NextPagesNotice) {
                            Write-Host "[GitHub Pages] Still waiting for deployment of $LastEndpoint."
                            $NextPagesNotice = $CheckedAt.AddSeconds(60)
                        }
                    }
                }
                Start-Sleep -Seconds 1
            }
        } finally {
            Stop-HostProcess $Tunnel
        }
        if (-not $Server.HasExited -and -not $Signal.WaitOne(0)) {
            Write-Host "Pinggy disconnected. Reconnecting in 3 seconds."
            Start-Sleep -Seconds 3
        }
    }
    if ($Server.HasExited) {
        throw "MacawServer exited. Check $ServerLog."
    }
} finally {
    try {
        Stop-HostProcess $Server
        if ($null -ne $ServerLogReader) {
            Write-ServerLog $ServerLogReader
        }
        if ($LastEndpoint) {
            try {
                Set-ServerAddress '' 0 $LastEndpoint
            } catch {
                Write-Warning 'GitHub could not clear server.json. Its previous address will expire automatically.'
            }
        }
    } finally {
        if ($null -ne $ServerLogReader) {
            $ServerLogReader.Dispose()
        }
        if ($null -ne $Signal) {
            $Signal.Dispose()
        }
        if ($OwnLock) {
            $Lock.ReleaseMutex()
        }
        $Lock.Dispose()
    }
}
