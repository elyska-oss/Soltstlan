# Check if a compatible version of ViGEmBus is already installed (1.17 or later)
try {
    $vigemBusPath = "$env:SystemRoot\System32\drivers\ViGEmBus.sys"
    $fileVersion = (Get-Item $vigemBusPath).VersionInfo.FileVersion

    if ($fileVersion -ge [System.Version]"1.17") {
        Write-Information "The installed version is 1.17 or later, no update needed. Exiting."
        exit 0
    }
}
catch {
    Write-Information "ViGEmBus driver not found or inaccessible, proceeding with installation."
}

# Install Virtual Gamepad
$scriptPath = Split-Path -Parent $MyInvocation.MyCommand.Path
$installerPath = Join-Path $scriptPath "vigembus_installer.exe"
# Recheck the pinned CMake download just before invoking the installer.
$expected = '155c50f1eec07bdc28d2f61a3e3c2c6c132fee7328412de224695f89143316bc'
if ((Get-FileHash -LiteralPath $installerPath -Algorithm SHA256 -ErrorAction Stop).Hash -ne $expected) {
    throw "ViGEmBus installer digest mismatch"
}
Start-Process `
    -FilePath $installerPath `
    -ArgumentList "/passive", "/promptrestart"
