# This file is installed beside package.sha256 in the private Windows x64 kit.
[CmdletBinding()]
param(
    [ValidateSet('Status','Install','Remove')][string]$Action = 'Status',
    [string]$AcceptCertificateSHA256,
    [switch]$RemoveOwned,
    [switch]$EnableForNewConfig
)
Set-StrictMode -Version 3
$ErrorActionPreference = 'Stop'
$pin = '7540e713c10dd84d0fa8b5bdc89d237245e8f22bb0e7ad4f42ffc2b75ec58fc8'
$manifestPin = '76bb6d73f81a69e116c45248747ab1d5f4669e1f92ee6aa8c1fe8fc914567d01'
$root = Split-Path -Parent $PSScriptRoot
$tool = Join-Path $root 'tools\soltstlan-vda.exe'
$driver = Join-Path $PSScriptRoot 'driver'
$receipt = 'SOFTWARE\Soltstlan\VirtualDisplayTrust'
$stores = 'Root','TrustedPublisher'
$phase = 'preflight'

function Get-Identity($Certificate) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash($Certificate.RawData)).Replace('-','') }
    finally { $sha.Dispose() }
}

function Assert-Package {
    $manifest = Join-Path $PSScriptRoot 'package.sha256'
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $manifest).Hash -ne $manifestPin) {
        throw 'Invalid virtual display manifest'
    }
    foreach ($entry in Get-Content -LiteralPath $manifest) {
        if ($entry -cnotmatch '^([a-f0-9]{64})  ((driver|notices)/[A-Za-z0-9_.-]+)$') { throw 'Invalid manifest entry' }
        $file = Join-Path $PSScriptRoot $Matches[2]
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $Matches[1]) {
            throw "Unapproved virtual display file $file"
        }
    }

    $cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new("$driver\SoltstlanVDA-test.cer")
    if ((Get-Identity $cert) -ne $pin -or $cert.HasPrivateKey -or
        $cert.Subject -ne 'CN=Soltstlan Virtual Display (Test Only)' -or $cert.Issuer -ne $cert.Subject) {
        throw 'Unexpected test certificate'
    }
    if ($Action -eq 'Install') {
        if ($cert.NotBefore -gt (Get-Date) -or $cert.NotAfter -le (Get-Date)) { throw 'Test certificate outside validity period' }
        $usage = $cert.Extensions['2.5.29.37'].EnhancedKeyUsages
        if ($usage.Count -ne 1 -or $usage[0].Value -ne '1.3.6.1.5.5.7.3.3' -or
            $cert.Extensions['2.5.29.19'].CertificateAuthority) { throw 'Expected a code signing leaf' }
        Add-Type -AssemblyName System.Security
        $catalog = [Security.Cryptography.Pkcs.SignedCms]::new()
        $catalog.Decode([IO.File]::ReadAllBytes("$driver\soltstlanvda.cat"))
        $catalog.CheckSignature($true)
        $dll = Get-AuthenticodeSignature -LiteralPath "$driver\SoltstlanVDA.dll"
        if ($catalog.SignerInfos.Count -ne 1 -or (Get-Identity $catalog.SignerInfos[0].Certificate) -ne $pin -or
            (Get-Identity $dll.SignerCertificate) -ne $pin) { throw 'Unexpected driver signer' }
    }
    return $cert
}

function Get-DeviceState {
    $state = & $tool status
    if ($LASTEXITCODE -ne 0 -or @($state).Count -ne 1 -or $state -cnotin 'absent','external','conflict','repair','ready') {
        throw 'Cannot establish device ownership'
    }
    return $state
}

function Test-Owned([string]$Name) {
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($receipt)
    if (!$key) { return $false }
    try {
        if ($key.GetValueNames() -notcontains $Name) { return $false }
        if ($key.GetValueKind($Name) -ne 'String' -or $key.GetValue($Name) -ne $pin) {
            throw 'Unknown trust receipt. Check the previous installation.'
        }
        return $true
    } finally { $key.Dispose() }
}

function Update-Trust([string]$Name, [bool]$Remove) {
    $owned = Test-Owned $Name
    if ($Remove -and !$owned) { return $false }
    $store = [Security.Cryptography.X509Certificates.X509Store]::new($Name,'LocalMachine')
    $key = $null
    try {
        $store.Open('ReadWrite,OpenExistingOnly')
        $existing = $store.Certificates.Find('FindByThumbprint',$certificate.Thumbprint,$false)
        if ($existing.Count -gt 1 -or ($existing.Count -eq 1 -and
            ((Get-Identity $existing[0]) -ne $pin -or $existing[0].HasPrivateKey))) {
            throw "Ambiguous certificate in $Name"
        }
        if (!$Remove -and $existing.Count) { return $false }
        $key = [Microsoft.Win32.Registry]::LocalMachine.CreateSubKey($receipt)
        if ($Remove) {
            if ($existing.Count) { $store.Remove($existing[0]) }
            $key.DeleteValue($Name,$false)
        } else {
            $store.Add($certificate)
            try { $key.SetValue($Name,$pin) }
            catch { $store.Remove($certificate); throw }
        }
        return $true
    } finally {
        if ($key) { $key.Dispose() }
        $store.Close()
    }
}

function Enable-NewConfig {
    if (!$EnableForNewConfig) { return }
    $path = Join-Path $root 'soltstlan-config\soltstlan.conf'
    if (Test-Path -LiteralPath $path) {
        Write-Host 'Preserved configuration. Enable Headless Mode to use virtual screens by default.'
        return
    }
    # Do not truncate a configuration created concurrently by a service.
    $tmp = "$path.$([guid]::NewGuid().ToString('N')).tmp"
    $stream = [IO.File]::Open($tmp,'CreateNew','Write','None')
    try {
        try {
            $bytes = [Text.Encoding]::ASCII.GetBytes("headless_mode = enabled`r`n")
            $stream.Write($bytes,0,$bytes.Length)
        } finally { $stream.Dispose() }
        [IO.File]::Move($tmp,$path)
    } finally { if ([IO.File]::Exists($tmp)) { [IO.File]::Delete($tmp) } }
}

function Invoke-Management {
    if (![Environment]::Is64BitProcess -or [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
        throw 'Use 64-bit PowerShell on Windows x64'
    }
    if ($Action -eq 'Status') {
        Write-Host "Device $(Get-DeviceState)"
        foreach ($name in $stores) { Write-Host "$name owned $(Test-Owned $name)" }
        return 0
    }
    if (($Action -eq 'Install' -and $AcceptCertificateSHA256 -ne $pin) -or
        ($Action -eq 'Remove' -and !$RemoveOwned)) { throw 'Missing explicit approval' }
    $admin = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (!$admin.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { return 5 }
    if ($Action -eq 'Install' -and [Environment]::OSVersion.Version.Build -lt 22621) { return 12 }
    $script:phase = 'payload'
    $certificate = Assert-Package
    Invoke-Change
}

function Invoke-Change {
    $script:phase = 'ownership'
    $state = Get-DeviceState
    foreach ($name in $stores) { $null = Test-Owned $name }
    if ($state -eq 'conflict') { return 10 }
    if ($state -eq 'external') {
        Write-Host 'Existing compatible device and trust left unmanaged.'
        if ($Action -eq 'Install') {
            $script:phase = 'configuration'
            Enable-NewConfig
        }
        return 0
    }
    if ($Action -eq 'Remove') {
        if ($state -ne 'absent') {
            $script:phase = 'remove-device'
            & $tool uninstall | Out-Host
            if ($LASTEXITCODE -ne 0) { return $LASTEXITCODE }
            if ((Get-DeviceState) -ne 'absent') { throw 'Device still present. Trust retained.' }
        }
        $script:phase = 'remove-trust'
        foreach ($name in 'TrustedPublisher','Root') { $null = Update-Trust $name $true }
        return 0
    }

    $added = @()
    $complete = $false
    try {
        foreach ($name in $stores) {
            $script:phase = "trust-$name"
            if (Update-Trust $name $false) { $added += $name }
        }
        $script:phase = 'authenticode'
        foreach ($file in 'soltstlanvda.cat','SoltstlanVDA.dll') {
            # Allow a short interval for the machine trust store change to propagate.
            for ($attempt = 0; $attempt -lt 5; $attempt++) {
                if ($attempt) { Start-Sleep -Milliseconds 400 }
                $signature = Get-AuthenticodeSignature -LiteralPath "$driver\$file"
                if ($signature.Status -ne 'NotTrusted') { break }
            }
            if ($signature.Status -ne 'Valid' -or (Get-Identity $signature.SignerCertificate) -ne $pin) {
                throw "Windows rejected the signature on $file ($($signature.Status))"
            }
        }
        $script:phase = 'bind'
        & $tool install "$driver\SoltstlanVDA.inf" | Out-Host
        $code = $LASTEXITCODE
        if ($code -notin 0,3010) { return $code }
        $script:phase = 'readiness'
        if ($code -eq 0 -and (Get-DeviceState) -ne 'ready') { throw 'Device not ready' }
        $complete = $true
        $script:phase = 'configuration'
        Enable-NewConfig
        return $code
    } finally {
        # Never withdraw trust while a device or an unresolved receipt may need it.
        if (!$complete -and $added.Count -and (Get-DeviceState) -eq 'absent') {
            [Array]::Reverse($added)
            foreach ($name in $added) { $null = Update-Trust $name $true }
        }
    }
}

$lock = $null
$held = $false
try {
    $lock = [Threading.Mutex]::new($false,'Global\Soltstlan.VirtualDisplay.Management')
    try { $held = $lock.WaitOne(0) } catch [Threading.AbandonedMutexException] { $held = $true }
    if (!$held) { throw 'Another display operation is running' }
    $result = Invoke-Management
    Write-Host "Virtual display $Action returned $result (phase=$phase)"
    exit $result
} catch {
    [Console]::Error.WriteLine("Virtual display $Action failed (phase=$phase) " + $_.Exception.Message)
    exit 1
} finally {
    if ($held) { $lock.ReleaseMutex() }
    if ($lock) { $lock.Dispose() }
}
