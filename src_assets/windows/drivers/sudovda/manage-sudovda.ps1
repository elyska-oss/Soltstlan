# Run from the protected Soltstlan installation in 64-bit Windows PowerShell.
[CmdletBinding(SupportsShouldProcess, ConfirmImpact = 'High')]
param([ValidateSet('Inspect', 'Install', 'RemoveReceipt')] [string]$Action = 'Inspect')

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# No approved self-contained production package. Only a reviewed source change
# may supply Tag, Sha256 and SignerSha256. Never read them from the payload.
$release = $null
$root = Split-Path -Parent $PSScriptRoot
$receipt = Join-Path $root 'soltstlan-config/sudovda-receipt.json'
$owner = 'Soltstlan.SudoVDA.v1'

function Get-CertificateDigest($Certificate) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        [BitConverter]::ToString($sha.ComputeHash($Certificate.RawData)).Replace('-', '')
    } finally {
        $sha.Dispose()
    }
}

function Get-SudoVdaInventory {
    $certificates = foreach ($store in 'Root', 'TrustedPublisher') {
        foreach ($cert in Get-ChildItem -LiteralPath "Cert:\LocalMachine\$store") {
            if ($cert.Subject -eq 'CN=sudovda@su.mk') {
                [ordered]@{ Store = $store; Sha256 = Get-CertificateDigest $cert }
            }
        }
    }
    $packages = Get-WindowsDriver -Online | Where-Object {
        (Split-Path -Leaf $_.OriginalFileName) -eq 'SudoVDA.inf'
    } | Select-Object Driver, ProviderName, @{Name='Version'; Expression={ [string]$_.Version }}
    $devices = Get-CimInstance -ClassName Win32_PnPEntity | Where-Object {
        $_.HardwareID -contains 'ROOT\SudoMaker\SudoVDA' -or $_.HardwareID -contains 'SudoVDA'
    } | Select-Object Status, ConfigManagerErrorCode
    [ordered]@{
        Certificates = @($certificates)
        Packages = @($packages)
        Devices = @($devices)
    }
}

Write-Warning 'Root trust can affect the entire machine. TrustedPublisher can suppress installation prompts for other signed drivers. Soltstlan never imports certificates or removes shared drivers.'
if ($Action -eq 'Inspect') {
    Get-SudoVdaInventory | ConvertTo-Json -Depth 5
    return
}
if ($Action -eq 'RemoveReceipt') {
    if (!(Test-Path -LiteralPath $receipt)) { return }
    $file = Get-Item -LiteralPath $receipt
    if ($file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-Content -Raw -LiteralPath $receipt | ConvertFrom-Json).Owner -cne $owner) {
        throw 'Unrecognized receipt. Left intact.'
    }
    if ($PSCmdlet.ShouldProcess($receipt, 'Delete only the Soltstlan inventory receipt')) {
        Remove-Item -LiteralPath $receipt
    }
    return
}

if (!$release) {
    throw 'No approved SudoVDA release. Continue with a physical display or a separately verified existing driver.'
}
if ($release.Tag -notmatch '^[a-zA-Z0-9._-]+$' -or $release.Sha256 -notmatch '^[a-f0-9]{64}$' -or
    $release.SignerSha256 -notmatch '^[a-f0-9]{64}$') {
    throw 'Invalid release pins'
}
$source = "https://github.com/SudoMaker/SudoVDA/releases/download/$($release.Tag)/SudoVDASetup.exe"
$package = Join-Path $PSScriptRoot 'SudoVDASetup.exe'
# Keep the approved on-disk image open read-only through launch.
$handle = [IO.File]::Open($package, 'Open', 'Read', 'Read')
try {
    if ((Get-FileHash -InputStream $handle -Algorithm SHA256).Hash -ne $release.Sha256) {
        throw 'Unexpected installer digest'
    }
    $signature = Get-AuthenticodeSignature -LiteralPath $package
    if ($signature.Status -ne 'Valid' -or (Get-CertificateDigest $signature.SignerCertificate) -ne $release.SignerSha256) {
        throw 'Invalid installer signature or publisher'
    }
    $before = Get-SudoVdaInventory
    if ($before.Packages.Count -or $before.Devices.Count -or $before.Certificates.Count) {
        throw 'Existing shared SudoVDA resources detected. No changes made.'
    }
    if (!$PSCmdlet.ShouldProcess($source, 'Install a machine-wide virtual display driver')) { return }
    $record = [ordered]@{
        Owner = $owner
        Source = $source
        Sha256 = $release.Sha256
        Before = $before
        After = $null
        ExitCode = $null
    }
    # A pre-existing receipt requires manual review. Never overwrite a baseline.
    $stream = [IO.File]::Open($receipt, 'CreateNew', 'Write', 'None')
    try {
        $bytes = [Text.Encoding]::UTF8.GetBytes(($record | ConvertTo-Json -Depth 6))
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush()
        $process = Start-Process -FilePath $package -WorkingDirectory $PSScriptRoot -Wait -PassThru
        $record.ExitCode = $process.ExitCode
        $record.After = Get-SudoVdaInventory
        $stream.Position = 0
        $bytes = [Text.Encoding]::UTF8.GetBytes(($record | ConvertTo-Json -Depth 6))
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.SetLength($bytes.Length)
        if ($record.ExitCode -ne 0 -or !$record.After.Packages.Count -or !$record.After.Devices.Count -or
            $record.After.Certificates.Count) {
            throw 'Unexpected installation state. Review the receipt before continuing.'
        }
    } finally {
        $stream.Dispose()
    }
} finally {
    $handle.Dispose()
}
