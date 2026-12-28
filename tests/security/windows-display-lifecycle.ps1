# Run elevated in a clean disposable QEMU snapshot. This changes machine
# trust, PnP devices, service registration and a restricted firewall scope.
[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Mandatory)][string]$DisposableVm,
    [Parameter(Mandatory)][string]$PackageDirectory,
    [ValidateRange(1,1000)][int]$Cycles = 1,
    [Parameter(Mandatory)][string]$AcceptCertificateSHA256,
    [Parameter(Mandatory)][string]$Report
)
$ErrorActionPreference = 'Stop'
$pin = '7540e713c10dd84d0fa8b5bdc89d237245e8f22bb0e7ad4f42ffc2b75ec58fc8'
if ($AcceptCertificateSHA256 -ne $pin) { throw 'Expected the full approved test certificate SHA-256.' }
if ($env:CI -or $env:GITHUB_ACTIONS -or $env:RUNNER_ENVIRONMENT -or $env:GITHUB_EVENT_NAME -or
    !$env:ProgramW6432 -or [Environment]::OSVersion.Platform -ne 'Win32NT' -or
    [Environment]::OSVersion.Version.Build -lt 22621 -or
    [Runtime.InteropServices.RuntimeInformation]::ProcessArchitecture -ne 'X64' -or
    [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
    throw 'Use 64-bit PowerShell in a local, non-CI Windows 11 x64 test VM.'
}
$guest = Get-CimInstance Win32_ComputerSystem
$admin = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if ($guest.Manufacturer -ne 'QEMU' -or $guest.Name -ne $DisposableVm -or
    !$admin.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Specify the exact name of a disposable QEMU guest and run as administrator.'
}
$packages = @(Get-ChildItem -LiteralPath $PackageDirectory -File -Filter 'Soltstlan-*-vda-test-Windows-x64.exe')
if ($packages.Count -ne 1) { throw 'Expected exactly one private virtual display installer.' }
$installer = $packages[0].FullName
$installerHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $installer).Hash
$instance = 'ROOT\SOLTSTLANVDA\0000'
$hardware = 'Root\Soltstlan\SoltstlanVDA'
$registry = 'HKEY_LOCAL_MACHINE\SOFTWARE\Soltstlan'
$group = 'Soltstlan.Managed.Streaming.v1'
$sha = [Security.Cryptography.SHA256]::Create()

function Invoke-Check([string]$Name, [scriptblock]$Check) {
    $entry = [ordered]@{
        utc = [datetime]::UtcNow.ToString('o'); installerSHA256 = $installerHash
        cycle = $cycle; phase = $Name; passed = $false
    }
    $timer = [Diagnostics.Stopwatch]::StartNew()
    try {
        & $Check
        $entry.passed = $true
    } catch {
        $entry.error = $_.Exception.Message
        # Capture only allowlisted diagnostics, not driver logs, account
        # names, command lines or the contents of any pairing state.
        try {
            $log = Join-Path $root 'soltstlan-config\virtual-display-setup.log'
            if (Test-Path -LiteralPath $log -PathType Leaf) {
                $last = @(Get-Content -LiteralPath $log -Tail 12 |
                    Select-String -Pattern '\(phase=([A-Za-z-]{1,32})\)' | Select-Object -Last 1)
                if ($last.Count) { $entry.displayPhase = $last[0].Matches[0].Groups[1].Value }
            }
            $receipt = Get-Receipt
            $entry.ownedPackage = [bool]($receipt -match '(?m)^\+oem\d+\.inf\|')
            $entry.preexistingPackage = [bool]($receipt -match '(?m)^-oem\d+\.inf\|')
            $entry.ownedTrust = @('Root','TrustedPublisher' | Where-Object {
                [Microsoft.Win32.Registry]::GetValue("$registry\VirtualDisplayTrust",$_,$null) -eq $pin
            })
        } catch {
            $entry.diagnosticsUnavailable = $true
        }
        throw
    } finally {
        $entry.elapsedMs = $timer.ElapsedMilliseconds
        $line = $entry | ConvertTo-Json -Compress
        $writer.WriteLine($line)
        Write-Host $line
    }
}

function Invoke-Package([string]$File, [string]$Arguments, [switch]$ExpectFailure) {
    if ($File -eq $installer -and (Get-FileHash -LiteralPath $File).Hash -ne $installerHash) {
        throw 'The installer changed during the run.'
    }
    # NSIS parses /D and _?= as the whole remaining unquoted command line.
    $process = Start-Process $File -ArgumentList $Arguments -Wait -PassThru
    if (($process.ExitCode -ne 0) -ne [bool]$ExpectFailure -or $process.ExitCode -eq 3010) {
        throw "Unexpected package exit code $($process.ExitCode)"
    }
}

function Assert-App([bool]$Installed) {
    $service = Get-CimInstance Win32_Service -Filter "Name='SoltstlanService'"
    $rules = @(Get-NetFirewallRule -PolicyStore PersistentStore | Where-Object Name -Like "$group.*")
    if (!$Installed) {
        if ($service -or $rules.Count -or (Test-Path -LiteralPath "$root\soltstlan.exe")) {
            throw 'Expected no installed host, service or managed firewall rules.'
        }
        return
    }
    if ($service.PathName -ne ('"' + $root + '\tools\soltstlansvc.exe"') -or
        $service.StartMode -ne 'Manual' -or $service.State -ne 'Stopped' -or $rules.Count -ne 2) {
        throw 'Unexpected service or firewall registration.'
    }
    foreach ($rule in $rules) {
        $remote = ($rule | Get-NetFirewallAddressFilter).RemoteAddress -join ','
        if ($rule.Profile -ne 'Private' -or $rule.Group -ne $group -or
            ($rule | Get-NetFirewallApplicationFilter).Program -ne "$root\soltstlan.exe" -or
            ($remote -replace '/(32|255\.255\.255\.255)$','') -ne '192.0.2.18') {
            throw 'Unexpected firewall scope.'
        }
    }
}

function Get-Receipt {
    [Microsoft.Win32.Registry]::GetValue("$registry\VirtualDisplayInstaller",'Receipt',$null)
}

function Assert-Display([bool]$Installed) {
    $receipt = Get-Receipt
    $devices = @(Get-PnpDevice -Class Display | Where-Object {
        $_.HardwareID -contains $hardware -or $_.HardwareID -contains 'Root\SudoMaker\SudoVDA' -or
        $_.HardwareID -contains 'SudoVDA' -or $_.InstanceId -eq $instance
    })
    $infs = @(Get-ChildItem -LiteralPath "$env:windir\INF" -Filter 'oem*.inf' -File |
        Select-String -SimpleMatch -List -Pattern $hardware,'Root\SudoMaker\SudoVDA')
    if ($Installed) {
        if ($devices.Count -ne 1 -or $devices[0].InstanceId -ne $instance -or
            $devices[0].Status -ne 'OK' -or $devices[0].HardwareID -notcontains $hardware -or
            $infs.Count -ne 1 -or $receipt -ne "v1|$instance`n+$($infs[0].Filename)|$((Get-FileHash -LiteralPath $infs[0].Path).Hash)") {
            throw 'Expected exactly one healthy, owned display adapter and published driver package.'
        }
    } elseif ($null -ne $receipt -or $devices.Count -or $infs.Count) {
        throw 'Expected no VDA device, driver package or receipt.'
    }
    foreach ($store in 'Root','TrustedPublisher') {
        $owned = [Microsoft.Win32.Registry]::GetValue("$registry\VirtualDisplayTrust",$store,$null)
        $certs = @(Get-ChildItem "Cert:\LocalMachine\$store" | Where-Object Subject -EQ 'CN=Soltstlan Virtual Display (Test Only)')
        if ($Installed) {
            if ($owned -ne $pin -or $certs.Count -ne 1 -or $certs[0].HasPrivateKey -or
                [BitConverter]::ToString($sha.ComputeHash($certs[0].RawData)).Replace('-','') -ne $pin) {
                throw "Unexpected certificate or trust receipt in $store"
            }
        } elseif ($null -ne $owned -or $certs.Count) {
            throw "Expected no virtual display trust in $store"
        }
    }
}

function Assert-State([string]$Expected) {
    $status = & "$root\tools\soltstlan-vda.exe" status
    if ($LASTEXITCODE -ne 0 -or @($status).Count -ne 1 -or $status -cne $Expected) {
        throw "Expected helper state $Expected, got $status"
    }
}

function Assert-Preserved {
    if ((Get-FileHash -LiteralPath $config).Hash -ne $configHash -or
        (Get-FileHash -LiteralPath $pairing).Hash -ne $pairingHash -or
        (Get-FileHash -LiteralPath $scope).Hash -ne $scopeHash) {
        throw 'User settings, synthetic pairing state or firewall scope changed.'
    }
}

function Invoke-Cycle {
    $root = Join-Path $env:ProgramW6432 "Soltstlan M3 $([guid]::NewGuid().ToString('N'))"
    $config = Join-Path $root 'soltstlan-config\soltstlan.conf'
    $pairing = Join-Path $root 'soltstlan-config\soltstlan_state.json'
    $scope = Join-Path $root 'soltstlan-config\firewall-subnets.txt'
    $uninstaller = Join-Path $root 'Uninstall-Soltstlan.exe'
    $approved = "/S /AUTOSTART=0 /ACCEPTVDA=$pin /HEADLESS=1 /D=$root"
    Invoke-Check 'preflight' {
        foreach ($base in 'HKLM:\SOFTWARE','HKLM:\SOFTWARE\WOW6432Node') {
            if (Test-Path -LiteralPath "$base\Microsoft\Windows\CurrentVersion\Uninstall\Soltstlan") {
                throw 'Existing installation detected.'
            }
        }
        Assert-App $false
        Assert-Display $false
    }
    $null = New-Item -ItemType Directory -Path "$root\soltstlan-config"
    Set-Content -LiteralPath $scope -Encoding ASCII -Value '192.0.2.18/32'
    $scopeHash = (Get-FileHash -LiteralPath $scope).Hash

    Invoke-Check 'wrong-pin' {
        Invoke-Package $installer "/S /AUTOSTART=0 /HEADLESS=1 /D=$root" -ExpectFailure
        Invoke-Package $installer "/S /AUTOSTART=0 /ACCEPTVDA=$('0' * 64) /D=$root" -ExpectFailure
        Assert-App $false
        Assert-Display $false
    }
    Invoke-Check 'default-install' {
        Invoke-Package $installer "/S /AUTOSTART=0 /D=$root"
        Assert-App $true
        Assert-State 'absent'
        Assert-Display $false
        if (Test-Path -LiteralPath $config) { throw 'Default install wrote virtual display settings.' }
    }
    Invoke-Check 'tampered-package' {
        $inf = Join-Path $root 'virtual-display\driver\SoltstlanVDA.inf'
        $original = [IO.File]::ReadAllBytes($inf)
        try {
            [IO.File]::AppendAllText($inf,'; changed')
            $script = Join-Path $root 'virtual-display\manage.ps1'
            $arguments = "-NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File `"$script`" -Action Install -AcceptCertificateSHA256 $pin"
            Invoke-Package "$env:windir\System32\WindowsPowerShell\v1.0\powershell.exe" $arguments -ExpectFailure
            Assert-Display $false
        } finally {
            [IO.File]::WriteAllBytes($inf,$original)
        }
        Invoke-Package $uninstaller "/S _?=$root"
        Assert-App $false
        if (Test-Path -LiteralPath $config) { throw 'Default uninstall created a configuration.' }
    }
    Invoke-Check 'first-approved-install' {
        Invoke-Package $installer "/S /AUTOSTART=0 /ACCEPTVDA=$pin /D=$root"
        Assert-App $true
        Assert-State 'ready'
        Assert-Display $true
        if (Test-Path -LiteralPath $config) { throw 'Driver consent changed display preferences.' }
        Invoke-Package $installer $approved
        Assert-App $true
        Assert-State 'ready'
        Assert-Display $true
        if ([IO.File]::ReadAllText($config) -cnotmatch '^headless_mode = enabled(\r?\n)?\z') {
            throw 'Unexpected initial configuration.'
        }
    }
    $firstReceipt = Get-Receipt
    # Only create a synthetic state file in this cycle's fresh test folder.
    # The placeholder is deliberately unusable as a client certificate.
    $mock = '{"root":{"uniqueid":"m3","named_devices":[{"name":"M3 fixture","cert":"invalid","perm":0}]}}'
    $bytes = [Text.Encoding]::ASCII.GetBytes($mock)
    $file = [IO.File]::Open($pairing,'CreateNew','Write','None')
    try { $file.Write($bytes,0,$bytes.Length) } finally { $file.Dispose() }
    $pairingHash = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','')
    Set-Content -LiteralPath $config -Encoding ASCII -Value 'headless_mode = disabled','system_tray = disabled'
    $configHash = (Get-FileHash -LiteralPath $config).Hash
    Invoke-Check 'upgrade' {
        Invoke-Package $installer $approved
        Assert-App $true
        Assert-State 'ready'
        Assert-Display $true
        Assert-Preserved
        if ((Get-Receipt) -ne $firstReceipt) { throw 'Upgrade replaced the owned device package.' }
    }
    Invoke-Check 'repair' {
        # Remove only the exact node just created and independently verified.
        & "$env:windir\System32\pnputil.exe" /remove-device $instance | Out-Null
        if ($LASTEXITCODE) { throw "Fixture removal failed ($LASTEXITCODE)" }
        Assert-State 'repair'
        Invoke-Package $installer $approved
        Assert-App $true
        Assert-State 'ready'
        Assert-Display $true
        Assert-Preserved
    }
    Invoke-Check 'retain' {
        Invoke-Package $uninstaller "/S _?=$root"
        Assert-App $false
        Assert-Display $true
        Assert-Preserved
        Invoke-Package $installer "/S /AUTOSTART=0 /D=$root"
        Assert-App $true
        Assert-State 'ready'
        Assert-Preserved
        if ((Get-Receipt) -ne $firstReceipt) { throw 'Default maintenance changed the device receipt.' }
    }
    Invoke-Check 'remove-owned' {
        Invoke-Package $uninstaller "/S /REMOVEVDA=$pin _?=$root"
        Assert-App $false
        Assert-Display $false
        Assert-Preserved
    }
}

# Never append results from a previous run. Flush each phase for live monitoring.
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
$writer = [IO.StreamWriter]::new([IO.File]::Open($path,'CreateNew','Write','Read'),[Text.UTF8Encoding]::new($false))
try {
    $writer.AutoFlush = $true
    for ($cycle = 1; $cycle -le $Cycles; $cycle++) { Invoke-Cycle }
} finally {
    $writer.Dispose()
    $sha.Dispose()
}
