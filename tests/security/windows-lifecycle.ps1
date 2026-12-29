# Run only on a fresh disposable Windows x64 guest with administrator privileges.
[CmdletBinding(DefaultParameterSetName = 'Hosted', PositionalBinding = $false)]
param(
    [Parameter(ParameterSetName = 'Hosted')][switch]$DisposableRunner,
    [Parameter(ParameterSetName = 'Vm')][ValidateNotNullOrEmpty()][string]$DisposableVm,
    [Parameter(ParameterSetName = 'Vm')][switch]$CheckServiceStop,
    [Parameter(Mandatory, Position = 0)][string]$PackageDirectory
)
$ErrorActionPreference = 'Stop'
if (!$IsWindows -or !$env:ProgramW6432 -or
    [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64' -or
    [Runtime.InteropServices.RuntimeInformation]::ProcessArchitecture -ne 'X64') {
    throw 'This system test requires x64 PowerShell on Windows x64.'
}
if ($PSCmdlet.ParameterSetName -eq 'Vm') {
    if ($env:CI -or $env:GITHUB_ACTIONS -or $env:RUNNER_ENVIRONMENT -or $env:GITHUB_EVENT_NAME) {
        throw 'The local VM option is unavailable in CI.'
    }
    $guest = Get-CimInstance Win32_ComputerSystem
    if (!$DisposableVm -or $guest.Manufacturer -ne 'QEMU' -or $guest.Name -ne $DisposableVm) {
        throw 'Specify the exact computer name of an isolated, disposable QEMU guest.'
    }
} elseif (!$DisposableRunner -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or
    $env:GITHUB_EVENT_NAME -ne 'workflow_dispatch') {
    throw 'The hosted test requires manual dispatch on an isolated GitHub-hosted Windows runner.'
}
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run the lifecycle test as administrator in the disposable guest.'
}
$packages = @(Get-ChildItem -LiteralPath $PackageDirectory -Filter 'Soltstlan-*-Windows-x64.exe')
if ($packages.Count -ne 1) { throw 'Expected exactly one NSIS installer' }
$root = Join-Path $env:ProgramW6432 'Soltstlan'
if ($DisposableVm) {
    # Uninstallation deliberately preserves the original host's configuration.
    # Never reuse it across VM test runs, even if SCM registration is gone.
    $root = Join-Path $env:ProgramW6432 "Soltstlan Test $([guid]::NewGuid().ToString('N'))"
    Write-Host "Disposable test directory $root"
}
$exe = Join-Path $root 'soltstlan.exe'
$config = Join-Path $root 'soltstlan-config\soltstlan.conf'
$scopes = Join-Path $root 'soltstlan-config\firewall-subnets.txt'
$legacyMarker = Join-Path $root 'soltstlan-config\legacy-cleanup-ran'
$group = 'Soltstlan.Managed.Streaming.v1'
$service = 'SoltstlanService'
if ((Test-Path -LiteralPath $root) -or (Get-Service $service -ErrorAction SilentlyContinue) -or
    (Get-NetFirewallRule -Name "$group.*" -ErrorAction SilentlyContinue)) {
    throw 'Expected a clean runner'
}

function Get-ProtectedFirewallState {
    $rules = @(
        Get-NetFirewallRule -PolicyStore PersistentStore | Where-Object {
            $_.Name -eq $sentinel -or $_.Name -match 'Apollo|Sunshine' -or
            $_.DisplayName -match 'Apollo|Sunshine' -or $_.Group -match 'Apollo|Sunshine'
        }
        # A user may give a host rule an unrelated name and group.
        Get-NetFirewallApplicationFilter -PolicyStore PersistentStore |
            Where-Object Program -Match '\\(?:apollo|sunshine)(?:svc)?\.exe$' |
            Get-NetFirewallRule
    )
    if ($rules.Name -notcontains $sentinel) { throw 'Missing protected user firewall rule' }
    foreach ($rule in $rules | Sort-Object Name -Unique) {
        $app = $rule | Get-NetFirewallApplicationFilter
        $port = $rule | Get-NetFirewallPortFilter
        $address = $rule | Get-NetFirewallAddressFilter
        [ordered]@{
            Name = $rule.Name
            DisplayName = $rule.DisplayName
            Group = $rule.Group
            Enabled = [string]$rule.Enabled
            Action = [string]$rule.Action
            Direction = [string]$rule.Direction
            Profile = [string]$rule.Profile
            Program = $app.Program
            Protocol = [string]$port.Protocol
            LocalPort = @($port.LocalPort | Sort-Object)
            RemotePort = @($port.RemotePort | Sort-Object)
            LocalAddress = @($address.LocalAddress | Sort-Object)
            RemoteAddress = @($address.RemoteAddress | Sort-Object)
        } | ConvertTo-Json -Compress
    }
}

function Get-SharedState {
    @(
        Get-ProtectedFirewallState
        Get-ChildItem Cert:\LocalMachine\Root,Cert:\LocalMachine\TrustedPublisher |
            ForEach-Object { "$($_.PSParentPath) $($_.Thumbprint)" }
        Get-CimInstance Win32_PnPSignedDriver | Where-Object DeviceName -Match 'SudoVDA|SudoMaker|ViGEm|Nefarius' |
            ForEach-Object { "$($_.DeviceID) $($_.InfName) $($_.DriverVersion)" }
        Get-CimInstance Win32_SystemDriver -Filter "Name='ViGEmBus'" |
            ForEach-Object { "$($_.Name) $($_.PathName) $($_.StartMode)" }
        Get-CimInstance Win32_Service | Where-Object Name -Match 'Apollo|Sunshine' |
            ForEach-Object { "$($_.Name) $($_.PathName) $($_.StartMode)" }
    ) | Sort-Object
}

function Assert-SharedState([string]$Phase, [string[]]$Expected) {
    if (Compare-Object $Expected @(Get-SharedState) -CaseSensitive) {
        throw "Shared resources changed during $Phase"
    }
}

function Assert-Installed([int]$Port, [string]$Mode = 'Manual', [string]$Scope = 'LocalSubnet') {
    if (Test-Path -LiteralPath (Join-Path $PackageDirectory 'Soltstlan.cdx.json')) {
        & "$PSScriptRoot/windows-payload.ps1" -Installer $packages[0].FullName -Root $root
    }
    $svc = Get-CimInstance Win32_Service -Filter "Name='$service'"
    if ($svc.PathName -ne ('"' + $root + '\tools\soltstlansvc.exe"') -or $svc.StartMode -ne $Mode) {
        throw 'Invalid SCM ImagePath or start mode'
    }
    $expected = @{ TCP = @(($Port - 5),$Port,($Port + 21)); UDP = @(($Port + 9),($Port + 10),($Port + 11)) }
    foreach ($protocol in $expected.Keys) {
        $rule = Get-NetFirewallRule -Name "$group.$protocol" -PolicyStore PersistentStore
        $filter = $rule | Get-NetFirewallPortFilter
        # NetSecurity can normalize adjacent ports to an inclusive range.
        $ports = foreach ($value in $filter.LocalPort) {
            if ($value -match '^(\d+)-(\d+)$') {
                $first = [int]$Matches[1]
                $last = [int]$Matches[2]
                if ($last -lt $first -or $last - $first -gt 2) { throw 'Invalid port range' }
                $first..$last
            } else {
                [int]$value
            }
        }
        $remote = ($rule | Get-NetFirewallAddressFilter).RemoteAddress -join ','
        if ($rule.Group -ne $group -or $rule.Enabled -ne 'True' -or
            $rule.Profile -ne 'Private' -or $rule.Action -ne 'Allow' -or $rule.Direction -ne 'Inbound' -or
            ($rule | Get-NetFirewallApplicationFilter).Program -ne $exe -or
            ($remote -replace '/(32|255\.255\.255\.255)$','') -ne $Scope -or
            $filter.Protocol -ne $protocol -or
            (Compare-Object $ports $expected[$protocol])) {
            throw "Invalid $protocol firewall scope"
        }
    }
}

function Invoke-Installer([string]$File, [string]$Arguments) {
    if ($DisposableVm -and $File -eq $packages[0].FullName) {
        $Arguments += " /D=$root"
    }
    $result = Start-Process -FilePath $File -ArgumentList $Arguments -Wait -PassThru
    if ($result.ExitCode) { throw "Installer failed with $($result.ExitCode)" }
}

function Assert-StartupLogPrivacy {
    # --version runs the installed parser and both logging paths without starting a streaming host.
    $log = Join-Path $root 'soltstlan-config\soltstlan.log'
    $stdout = Join-Path $root 'soltstlan-config\fixture-stdout.txt'
    $stderr = Join-Path $root 'soltstlan-config\fixture-stderr.txt'
    foreach ($level in 'info', 'verbose') {
        Set-Content -LiteralPath $config -Encoding ascii -Value @(
            "min_log_level = $level"
            'sunshine_name = private-fixture-name'
            'global_prep_cmd = [{"do":"private-fixture-do","undo":"private-fixture-undo"}]'
            'server_cmd = [{"name":"test","cmd":"private-fixture-server"}]'
        )
        $result = Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList '--version' -Wait -PassThru `
            -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        if ($result.ExitCode -or !(Select-String -Quiet -SimpleMatch 'version: ' -LiteralPath $log) -or
            !(Select-String -Quiet -SimpleMatch 'version: ' -LiteralPath $stdout)) {
            throw "Missing startup diagnostics at $level"
        }
        if (Select-String -Quiet -SimpleMatch 'private-fixture-' -LiteralPath $stdout,$stderr,$log) {
            throw "Startup exposed a configuration value at $level"
        }
    }
    if (!(Test-Path -LiteralPath "$log.backup") -or
        (Select-String -Quiet -SimpleMatch 'private-fixture-' -LiteralPath "$log.backup")) {
        throw 'Missing or unsafe rotated log'
    }
}

function Get-ReadyHost {
    $deadline = [DateTime]::UtcNow.AddSeconds(60)
    do {
        $app = Get-Process -Name soltstlan -ErrorAction SilentlyContinue | Where-Object Path -EQ $exe
        if ($app) {
            $listener = @(Get-NetTCPConnection -State Listen -OwningProcess $app.Id -LocalPort 47990 -ErrorAction SilentlyContinue)
            if ($listener.Count) { break }
        }
        Start-Sleep -Milliseconds 500
    } while ([DateTime]::UtcNow -lt $deadline)
    if (!$app -or $listener.Count -ne 1 -or $listener[0].LocalAddress -ne '127.0.0.1') {
        throw 'Expected a running host with a loopback-only management listener'
    }
    return $app
}

function Assert-ServiceStop {
    # A stopped wrapper alone can mask a forced termination of its host.
    try {
        Start-Service -Name $service
        $app = Get-ReadyHost
        # A manual service running at upgrade time must come back, still manual.
        $null = $app.Handle
        Invoke-Installer $packages[0].FullName '/S'
        if (!$app.WaitForExit(5000) -or $app.ExitCode -ne 0) {
            throw 'Upgrade did not stop the previous host cleanly'
        }
        $app.Dispose()
        $app = Get-ReadyHost
        Assert-Installed 47989 Manual '192.0.2.18'
        # Retain a handle across Stop-Service so the exit code remains available.
        $null = $app.Handle
        Stop-Service -Name $service
        if (!$app.WaitForExit(5000) -or $app.ExitCode -ne 0) {
            throw "Host did not exit cleanly (code $($app.ExitCode))"
        }
    } finally {
        Stop-Service -Name $service
        if ($app) { $app.Dispose() }
    }
}

$sentinel = "Soltstlan.Tests.$([guid]::NewGuid())"
# A disabled user entry with the legacy display name and program must survive.
$null = New-NetFirewallRule -PolicyStore PersistentStore -Name $sentinel -DisplayName Soltstlan -Program $exe `
    -Enabled False -Action Block -Profile Private -Protocol TCP -LocalPort 41234 -RemoteAddress '192.0.2.18'
try {
    $before = @(Get-SharedState)
    $initialScope = 'LocalSubnet'
    if ($CheckServiceStop) {
        # Limit the fixture before a fresh install starts the service.
        $initialScope = '192.0.2.18'
        $null = New-Item -ItemType Directory -Path "$root\soltstlan-config"
        Set-Content -LiteralPath $config -Encoding ascii -Value 'system_tray = disabled','enable_discovery = disabled','install_steam_audio_drivers = disabled'
        Set-Content -LiteralPath $scopes -Encoding ascii -Value "$initialScope/32"
        Invoke-Installer $packages[0].FullName '/S'
        Assert-Installed 47989 Auto $initialScope
        if ((Get-Service $service).Status -ne 'Running') { throw 'Fresh install did not start the service' }
        $started = Get-ReadyHost
        $started.Dispose()
        Stop-Service -Name $service
        # A stopped automatic service stays stopped on a plain upgrade.
        Invoke-Installer $packages[0].FullName '/S'
        Assert-Installed 47989 Auto $initialScope
        if ((Get-Service $service).Status -ne 'Stopped') { throw 'Upgrade restarted a stopped service' }
    }
    # The unattended CI path must never start a streaming host.
    Invoke-Installer $packages[0].FullName '/S /AUTOSTART=0'
    Assert-Installed 47989 Manual $initialScope
    if ((Get-Service $service).Status -ne 'Stopped') { throw 'Startup opt-out was ignored' }
    if ((Test-Path -LiteralPath "$root\scripts\install-gamepad.ps1") -or
        (Test-Path -LiteralPath "$root\scripts\vigembus_installer.exe")) {
        throw 'Unexpected gamepad component in the default installation'
    }
    Assert-SharedState 'initial installation' $before
    & "$root\scripts\install-service.bat"
    if ($LASTEXITCODE) { throw 'SCM upgrade failed' }
    Assert-Installed 47989 Manual $initialScope
    Assert-SharedState 'service re-registration' $before
    if ($CheckServiceStop) {
        Assert-ServiceStop
        Assert-SharedState 'service stop' $before
    }
    Assert-StartupLogPrivacy
    Set-Content -LiteralPath $config -Encoding ascii -Value 'port = 50000','lan_encryption_mode = 1','origin_web_ui_allowed = lan'
    Set-Content -LiteralPath $scopes -Encoding ascii -Value '192.0.2.19/32'
    $hash = (Get-FileHash $config).Hash
    $scopeHash = (Get-FileHash $scopes).Hash
    Set-Service -Name $service -StartupType Disabled
    # Stand in for the old bootstrap deletion script without touching other rules.
    Set-Content -LiteralPath "$root\scripts\delete-firewall-rule.bat" -Encoding ascii -Value "@echo legacy > `"$legacyMarker`""
    Invoke-Installer $packages[0].FullName '/S'
    Assert-Installed 50000 Disabled '192.0.2.19'
    Assert-SharedState 'upgrade' $before
    if ((Test-Path -LiteralPath $legacyMarker) -or
        (Get-FileHash $config).Hash -ne $hash -or (Get-FileHash $scopes).Hash -ne $scopeHash) {
        throw 'Upgrade ran legacy cleanup or changed existing settings'
    }
    Invoke-Installer "$root\Uninstall-Soltstlan.exe" "/S _?=$root"
    Assert-SharedState 'removal' $before
    if ((Get-Service $service -ErrorAction SilentlyContinue) -or
        (Get-NetFirewallRule -Name "$group.*" -ErrorAction SilentlyContinue) -or
        (Get-FileHash $config).Hash -ne $hash -or
        (Test-Path -LiteralPath $legacyMarker) -or (Get-FileHash $scopes).Hash -ne $scopeHash) {
        throw 'Uninstall or resource preservation check failed'
    }
} finally {
    Get-NetFirewallRule -Name $sentinel -PolicyStore PersistentStore -ErrorAction SilentlyContinue | Remove-NetFirewallRule
}
