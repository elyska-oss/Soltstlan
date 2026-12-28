# Inventory providers and process launch are isolated mocks. The fake EXE is plain text.
$ErrorActionPreference = 'Stop'
$WarningPreference = 'SilentlyContinue'
$fixture = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$manager = Join-Path $fixture 'scripts/manage-sudovda.ps1'
$installer = Join-Path $fixture 'scripts/SudoVDASetup.exe'
$state = Join-Path $fixture 'soltstlan-config/sudovda-receipt.json'
$source = Get-Content -Raw -LiteralPath "$PSScriptRoot/../../src_assets/windows/drivers/sudovda/manage-sudovda.ps1"
$scenario = @{ Shared = $false; Cert = $false; Valid = 'Valid'; Launches = 0; ExitCode = 0 }
$publisher = @{ RawData = [byte[]](1,2,3); Subject = 'CN=sudovda@su.mk' }

function Get-ChildItem($LiteralPath) {
    if ($LiteralPath -notin 'Cert:\LocalMachine\Root', 'Cert:\LocalMachine\TrustedPublisher') { throw 'Unexpected store' }
    if ($scenario.Cert) { $publisher }
}
function Get-CimInstance($ClassName) {
    if ($scenario.Shared) {
        [pscustomobject]@{ HardwareID = @('ROOT\SudoMaker\SudoVDA'); Status = 'OK'; ConfigManagerErrorCode = 0 }
    }
}
function Get-WindowsDriver([switch]$Online) {
    if ($scenario.Shared) {
        [pscustomobject]@{ OriginalFileName = '/packages/SudoVDA.inf'; Driver = 'oem1.inf'; Version = '1'; ProviderName = 'Mock' }
    }
}
function Get-AuthenticodeSignature($LiteralPath) {
    @{ Status = $scenario.Valid; SignerCertificate = $publisher }
}
function Start-Process($FilePath, $WorkingDirectory, [switch]$Wait, [switch]$PassThru) {
    if ([IO.Path]::GetFullPath($FilePath) -ne [IO.Path]::GetFullPath($installer) -or !(Test-Path -LiteralPath $state)) { throw 'Missing baseline' }
    $scenario.Launches++
    $scenario.Shared = $true
    @{ ExitCode = $scenario.ExitCode }
}
function Assert-Refusal([scriptblock]$Run, $Reason) {
    try { & $Run } catch {
        if ($_.Exception.Message -match $Reason) { return }
        throw
    }
    throw "Did not reject $Reason"
}

try {
    $null = New-Item -ItemType Directory -Path "$fixture/scripts", "$fixture/soltstlan-config" -Force
    Set-Content -LiteralPath $manager -Value $source
    Assert-Refusal { & $manager -Action Install -Confirm:$false } 'No approved'
    Set-Content -LiteralPath $installer -Value 'fixture'
    $hash = (Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash
    $pins = "@{ Tag = 'test'; Sha256 = '$hash'; SignerSha256 = '039058c6f2c0cb492c533b0a4d14ef77cc0f78abccced5287d84a1a2011cfb81' }"
    Set-Content -LiteralPath $manager -Value ($source.Replace('$release = $null', '$release = ' + $pins))
    $install = { & $manager -Action Install -Confirm:$false }
    Set-Content -LiteralPath $installer -Value 'changed'
    Assert-Refusal $install 'digest'
    Set-Content -LiteralPath $installer -Value 'fixture'
    $scenario.Valid = 'NotTrusted'
    Assert-Refusal $install 'signature'
    $scenario.Valid = 'Valid'
    $publisher.RawData = [byte[]](4,5,6)
    Assert-Refusal $install 'publisher'
    $publisher.RawData = [byte[]](1,2,3)
    $scenario.Cert = $true
    $report = & $manager | ConvertFrom-Json
    if ($report.Certificates.Count -ne 2) { throw 'Missing certificate inventory' }
    Assert-Refusal $install 'shared'
    $scenario.Cert = $false
    $scenario.Shared = $true
    Assert-Refusal $install 'shared'
    $scenario.Shared = $false
    & $manager -Action Install -WhatIf
    if ($scenario.Launches -or (Test-Path -LiteralPath $state)) { throw 'Implicit installation' }
    & $install
    $record = Get-Content -Raw -LiteralPath $state | ConvertFrom-Json
    if ($record.Before.Devices.Count -or $record.After.Devices.Count -ne 1 -or
        $record.After.Packages[0].Driver -ne 'oem1.inf' -or $scenario.Launches -ne 1) { throw 'Invalid receipt' }
    Assert-Refusal $install 'shared'
    & $manager -Action RemoveReceipt -WhatIf
    if (!(Test-Path -LiteralPath $state)) { throw 'Implicit cleanup' }
    & $manager -Action RemoveReceipt -Confirm:$false
    if ((Test-Path -LiteralPath $state) -or !$scenario.Shared) { throw 'Unsafe cleanup' }
    $scenario.Shared = $false
    $scenario.ExitCode = 1
    Assert-Refusal $install 'Unexpected installation state'
    if ((Get-Content -Raw -LiteralPath $state | ConvertFrom-Json).ExitCode -ne 1) { throw 'Failure not recorded' }
    $scenario.Shared = $false
    try { & $install } catch [System.IO.IOException] { }
    if ($scenario.Launches -ne 2) { throw 'Overwrote existing baseline' }
    Set-Content -LiteralPath $state -Value '{"Owner":"Apollo"}'
    Assert-Refusal { & $manager -Action RemoveReceipt -Confirm:$false } 'Unrecognized'
    if (!(Test-Path -LiteralPath $state)) { throw 'Deleted foreign receipt' }
} finally {
    if (Test-Path -LiteralPath $fixture) { Remove-Item -LiteralPath $fixture -Recurse -Force }
}
