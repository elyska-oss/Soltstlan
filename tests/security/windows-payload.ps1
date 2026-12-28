# Compare the default NSIS selection to its accompanying build inventory.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Installer,
    [Parameter(Mandatory)][string]$Root
)
$ErrorActionPreference = 'Stop'
$inventory = Join-Path (Split-Path -Parent $Installer) 'Soltstlan.cdx.json'
$bom = Get-Content -Raw -LiteralPath $inventory | ConvertFrom-Json -AsHashtable
function Assert-FileHash($Record, [string]$Path) {
    $expected = @($Record.hashes | Where-Object alg -EQ 'SHA-256')
    if ($expected.Count -ne 1 -or $expected[0].content -ne (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash) {
        throw "SBOM hash mismatch for $Path"
    }
}
Assert-FileHash $bom.metadata.component $Installer
# Only read known installation paths. The opt-in gamepad component may be absent.
$paths = 'soltstlan.exe','tools/soltstlansvc.exe','tools/audio-info.exe','tools/dxgi-info.exe','zlib1.dll'
if ((Split-Path -Leaf $Installer) -like '*-vda-test-Windows-x64.exe') {
    $paths += 'tools/soltstlan-vda.exe','virtual-display/manage.ps1','virtual-display/package.sha256',
        'virtual-display/driver/SoltstlanVDA.dll','virtual-display/driver/SoltstlanVDA.inf',
        'virtual-display/driver/soltstlanvda.cat','virtual-display/driver/SoltstlanVDA-test.cer',
        'virtual-display/notices/MS-PL.txt','virtual-display/notices/SudoMaker-README.md'
}
foreach ($name in $paths) {
    $files = @($bom.components | Where-Object { $_.type -eq 'file' -and $_.name -ceq $name })
    if ($files.Count -ne 1) { throw "Expected one packaged file record for $name" }
    Assert-FileHash $files[0] (Join-Path $Root $name)
    Write-Host "Verified installed $name"
}
