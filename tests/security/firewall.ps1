$ErrorActionPreference = 'Stop'
$rules = @{ Custom = @{ Group = 'User' } }
function Get-NetFirewallRule($Name, $PolicyStore, $ErrorAction) { $rules[$Name] }
function Get-NetFirewallApplicationFilter($AssociatedNetFirewallRule) { $AssociatedNetFirewallRule }
function Remove-NetFirewallRule($InputObject) { $rules.Remove($InputObject.Name) }
function New-NetFirewallRule($Name,$Group,$Program,$Protocol,$LocalPort,$Profile,$RemoteAddress,$PolicyStore,$DisplayName,$Direction,$Action,$Enabled) {
    if ($Profile -ne 'Private' -or $Direction -ne 'Inbound' -or $Action -ne 'Allow' -or
        $Program -notlike '*/soltstlan.exe' -and $Program -notlike '*\soltstlan.exe') { throw 'Scope' }
    $rules.Add($Name, $PSBoundParameters)
}
$path = "$PSScriptRoot/../../src_assets/windows/misc/firewall/firewall.ps1"
$id = 'Soltstlan.Managed.Streaming.v1'
& $path
& $path
if ($rules.Count -ne 3 -or ($rules["$id.TCP"].LocalPort -join ',') -ne '47984,47989,48010' -or
    ($rules["$id.UDP"].LocalPort -join ',') -ne '47998,47999,48000' -or
    ($rules["$id.UDP"].RemoteAddress -join ',') -ne 'LocalSubnet') { throw 'Defaults' }
& $path -BasePort 50000 -TrustedSubnet '10.20.1.0/24'
if (($rules["$id.TCP"].LocalPort -join ',') -ne '49995,50000,50021' -or
    ($rules["$id.UDP"].RemoteAddress -join ',') -ne '10.20.1.0/24') { throw 'Upgrade' }
$rules["$id.TCP"].Group = 'User'
& $path -Action Remove
& $path -Action Remove
if ($rules.Count -ne 2 -or !$rules.Custom -or !$rules["$id.TCP"]) { throw 'Ownership' }

# Exercise discovery using a disposable copy of the package layout.
$fixture = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
try {
    $null = New-Item -ItemType Directory -Path "$fixture/scripts", "$fixture/soltstlan-config" -Force
    Copy-Item -LiteralPath $path -Destination "$fixture/scripts"
    $script = "$fixture/scripts/firewall.ps1"
    $rules = @{}
    Set-Content -Path "$fixture/soltstlan-config/soltstlan.conf" -Value "# port = 47000`nport = 50123 # LAN"
    $file = "$fixture/soltstlan-config/firewall-subnets.txt"
    Set-Content -Path $file -Value '10.23.0.0/24','fd00:23::/64'
    & $script
    if (($rules["$id.TCP"].LocalPort -join ',') -ne '50118,50123,50144' -or
        ($rules["$id.UDP"].RemoteAddress -join ',') -ne '10.23.0.0/24,fd00:23::/64') { throw 'Config' }
    Set-Content -Path "$fixture/soltstlan-config/soltstlan.conf" -Value 'port = "50001"'
    & $script
    if (($rules["$id.UDP"].LocalPort -join ',') -ne '50010,50011,50012') { throw 'Quoted port' }
    Set-Content -Path "$fixture/soltstlan-config/soltstlan.conf" -Value 'port = "0xC350" # LAN'
    & $script
    if (($rules["$id.TCP"].LocalPort -join ',') -ne '49995,50000,50021') { throw 'Hexadecimal port' }
    foreach ($port in 1019,1029,65514) {
        & $script -BasePort $port
        if ($rules["$id.TCP"].LocalPort[0] -ne ($port - 5) -or
            $rules["$id.TCP"].LocalPort[2] -ne ($port + 21)) { throw 'Base port boundary' }
    }
    foreach ($scope in @('Any','0.0.0.0/0','::/0','10.2.0.0/33','')) {
        Set-Content -Path $file -Value $scope
        $failed = $false
        try { & $script } catch { $failed = $true }
        if (!$failed -or $rules.Count -ne 2) { throw 'Scope validation' }
    }
    & $script -Action Remove
    if ($rules.Count) { throw 'Remove must work with invalid config' }
} finally {
    Remove-Item -Recurse -Force -LiteralPath $fixture
}
