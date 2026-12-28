# Exercise the transaction with in-memory stores and a fake native helper.
# Load only the decision and config functions, never the script entry point.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3
$path = (Resolve-Path "$PSScriptRoot/../../scripts/virtual-display/manage.ps1").Path
$tokens = $errors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile($path,[ref]$tokens,[ref]$errors)
if ($errors) { throw $errors[0] }
foreach ($name in 'Invoke-Change','Enable-NewConfig') {
    $definition = $ast.Find({ param($entry)
        $entry -is [Management.Automation.Language.FunctionDefinitionAst] -and $entry.Name -eq $name
    },$false)
    Set-Item "Function:\$name" $definition.Body.GetScriptBlock()
}
$stores = 'Root','TrustedPublisher'
$driver = 'mock'
$pin = 'expected'
$EnableForNewConfig = $false
$tool = {
    param($Command)
    $fixture.calls++
    # Keep simulated failures local to this script so the runner sees its own exit code.
    $script:LASTEXITCODE = $fixture.code
    if (!$fixture.code) { $fixture.device = if ($Command -eq 'install') { 'ready' } else { 'absent' } }
}
function Test-Owned($Name) { $fixture.trust[$Name] -eq 'owned' }
function Get-DeviceState { $fixture.device }
function Get-Identity($Certificate) { $Certificate }
function Get-AuthenticodeSignature($LiteralPath) {
    @{ Status = $fixture.status; SignerCertificate = $fixture.signer }
}
function Update-Trust($Name, $Remove) {
    if ($Remove) {
        if (!(Test-Owned $Name)) { return $false }
        $fixture.trust.Remove($Name)
    } else {
        if ($fixture.trust.ContainsKey($Name)) { return $false }
        $fixture.trust[$Name] = 'owned'
    }
    return $true
}
function Assert-Change($Expected, $Calls, $Count) {
    $code = Invoke-Change
    if ($code -ne $Expected -or $fixture.calls -ne $Calls -or $fixture.trust.Count -ne $Count) {
        throw "Unexpected result $code, $($fixture.calls) calls and $($fixture.trust.Count) trust entries."
    }
}

$fixture = @{device='absent'; calls=0; code=0; status='Valid'; signer=$pin; trust=@{Root='external'}}
$Action = 'Install'
Assert-Change 0 1 2
Assert-Change 0 2 2
$Action = 'Remove'
$fixture.code = 3010
Assert-Change 3010 3 2
$fixture.code = 0
Assert-Change 0 4 1
if ($fixture.trust.Root -ne 'external') { throw 'Pre-existing root removed' }
foreach ($Action in 'Install','Remove') {
    $fixture.device = 'external'
    Assert-Change 0 4 1
    $fixture.device = 'conflict'
    Assert-Change 10 4 1
}
$Action = 'Install'
$fixture.device = 'absent'
$fixture.code = 1
Assert-Change 1 5 1
$fixture.trust.Clear()
$fixture.signer = 'unexpected'
try {
    Invoke-Change
    throw 'Unexpected success'
} catch { if ($_.Exception.Message -notmatch '^Windows rejected') { throw } }
if ($fixture.calls -ne 5 -or $fixture.trust.Count) { throw 'Signature refusal left changes' }
$fixture.signer = $pin
$fixture.device = 'repair'
Assert-Change 1 6 2
$fixture.device = 'absent'
$Action = 'Remove'
Assert-Change 0 6 0

$root = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
try {
    $null = New-Item -ItemType Directory -Path "$root/soltstlan-config"
    $config = Join-Path $root 'soltstlan-config/soltstlan.conf'
    $EnableForNewConfig = $true
    Enable-NewConfig
    if ((Get-Content -Raw $config).Trim() -ne 'headless_mode = enabled') { throw 'Missing default' }
    Set-Content -LiteralPath $config -Value 'headless_mode = disabled'
    Enable-NewConfig
    if ((Get-Content -Raw $config).Trim() -ne 'headless_mode = disabled') { throw 'Modified user settings' }
} finally {
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse }
}
Write-Host 'PASS simulated virtual display install, repair, rollback and removal'
