[CmdletBinding()]
param(
    [ValidateSet('Install','Remove')] [string]$Action = 'Install',
    [string[]]$TrustedSubnet = @('LocalSubnet'),
    [ValidateRange(1019,65514)] [int]$BasePort = 47989
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$program = Join-Path $root 'soltstlan.exe'
$group = 'Soltstlan.Managed.Streaming.v1'
$config = Join-Path $root 'soltstlan-config/soltstlan.conf'
$scopeFile = Join-Path $root 'soltstlan-config/firewall-subnets.txt'
if ($Action -eq 'Install' -and !$PSBoundParameters.ContainsKey('TrustedSubnet') -and (Test-Path -LiteralPath $scopeFile)) {
    $TrustedSubnet = @(Get-Content -LiteralPath $scopeFile | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}
if ($Action -eq 'Install' -and !$PSBoundParameters.ContainsKey('BasePort') -and (Test-Path -LiteralPath $config)) {
    foreach ($line in Get-Content -LiteralPath $config) {
        if ($line -cmatch '^\s*port\s*=') {
            if ($line -cnotmatch '^\s*port\s*=\s*("?)(0x[0-9a-fA-F]+|[0-9]+)\1\s*(?:#.*)?$') {
                throw 'Cannot determine streaming port. Supply -BasePort explicitly.'
            }
            $BasePort = [int]$Matches[2]
            break
        }
    }
}
if ($BasePort -lt 1019 -or $BasePort -gt 65514) { throw 'Invalid streaming port' }
if (!$TrustedSubnet) { throw 'Missing address scope' }
foreach ($scope in $TrustedSubnet) {
    if ($scope -eq 'LocalSubnet') { continue }
    if ($scope -notmatch '^([0-9a-f:.]+)/([1-9][0-9]{0,2})$') { throw 'Use explicit CIDRs' }
    $ip = [ipaddress]::Parse($Matches[1])
    if ([int]$Matches[2] -gt 8 * $ip.GetAddressBytes().Length) { throw 'Invalid CIDR' }
}

$ports = @{
    TCP = @(($BasePort - 5), $BasePort, ($BasePort + 21))
    UDP = @(($BasePort + 9), ($BasePort + 10), ($BasePort + 11))
}
# Check both identifiers before touching either rule. Display names are not unique.
$owned = @()
foreach ($protocol in $ports.Keys) {
    $name = "$group.$protocol"
    $rule = Get-NetFirewallRule -PolicyStore PersistentStore -Name $name -ErrorAction SilentlyContinue
    if (!$rule) { continue }
    if ($rule.Group -ne $group -or (Get-NetFirewallApplicationFilter -AssociatedNetFirewallRule $rule).Program -ne $program) {
        if ($Action -eq 'Remove') { continue }
        throw "Unmanaged rule occupies $name"
    }
    $owned += $rule
}
foreach ($rule in $owned) {
    Remove-NetFirewallRule -InputObject $rule
}
if ($Action -eq 'Install') {
    foreach ($protocol in $ports.Keys) {
        New-NetFirewallRule -PolicyStore PersistentStore -Name "$group.$protocol" -Group $group `
            -DisplayName "Soltstlan streaming ($protocol)" -Direction Inbound -Action Allow `
            -Program $program -Protocol $protocol -LocalPort $ports[$protocol] -Profile Private `
            -RemoteAddress $TrustedSubnet -Enabled True | Out-Null
    }
}
