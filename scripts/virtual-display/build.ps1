# Build a separate, unsigned x64 UMDF test package from the pinned SudoVDA sources.
# This tool does not install software, create a device or change certificate stores.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Output,
    [string]$VcRoot = $env:VCToolsInstallDir,
    [string]$KitsRoot = $env:WindowsSdkDir
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
foreach ($option in 'CL', '_CL_', 'LINK', '_LINK_') {
    if ([Environment]::GetEnvironmentVariable($option)) {
        throw "Use a clean build shell without implicit $option options"
    }
}
$kit = '10.0.26100.0'
$vc = (Resolve-Path -LiteralPath $VcRoot).Path
$sdk = (Resolve-Path -LiteralPath $KitsRoot).Path
$cl = "$vc\bin\Hostx64\x64\cl.exe"
$inf2cat = "$sdk\bin\$kit\x86\Inf2Cat.exe"
$infverif = "$sdk\tools\$kit\x64\InfVerif.exe"
$sourceRoot = (Resolve-Path -LiteralPath $Source).Path
$work = (New-Item -ItemType Directory -Path $Output).FullName
$stage = (New-Item -ItemType Directory -Path "$work\package").FullName

# Hash the copies that the compiler will see. Accept only git archive bytes from
# SudoMaker/SudoVDA a4b09fa2aa731a964d0cb5d139cb1e6240e4da12.
$pins = @{
    'AdapterOption.h' = '5948e1cceb8d2e659328a056ada1ef7be7732dc65f845dd6ce96fcba0e8baa75'
    'sudovda-ioctl.h' = 'dd924c9bd3918f75bdc1c1153ed16f23ae1658fde890d76f5f4f35397062dd73'
    'Driver.cpp' = '10a555cd3acd83ddd3deda51e321b8514b296b238df43e8a1249af4b0f458e48'
    'Driver.h' = '41b9fb6b227a43ca988af8ade5b420efa6093ca85f52444b479fe7c8a4e853d9'
    'Trace.h' = '3eca4dd904e24723e6c47546d91a7eb91f2c3e06323fb5a152c74174acd0f2d1'
    'edid.h' = '41993d6c0365b4b6f6dd97fa6d57d3687d3b399ff9e263e3fceb1b8be9b1df0e'
}
foreach ($name in $pins.Keys) {
    $subdir = if ($name -in 'AdapterOption.h', 'sudovda-ioctl.h') { 'Common\Include' }
              else { 'Virtual Display Driver (HDR)\SudoVDA' }
    Copy-Item -LiteralPath "$sourceRoot\$subdir\$name" -Destination $work
    if ((Get-FileHash -LiteralPath "$work\$name" -Algorithm SHA256).Hash -ne $pins[$name]) {
        throw "Unexpected upstream file: $name"
    }
}

# Isolate the package and registry settings. Keep the IOCTL interface GUID so
# the existing streaming host can open it on a machine with only one adapter.
$cpp = [IO.File]::ReadAllText("$work\Driver.cpp")
$cpp = $cpp.Replace('SOFTWARE\\SudoMaker\\SudoVDA', 'SOFTWARE\\Soltstlan\\SoltstlanVDA')
$cpp = $cpp.Replace('L"SudoMaker Virtual Display Adapter"', 'L"Soltstlan Virtual Display Adapter (Test)"')
$cpp = $cpp.Replace('L"SudoMaker"', 'L"Soltstlan"').Replace('L"SudoVDA"', 'L"SoltstlanVDA"')
[IO.File]::WriteAllText("$work\Driver.cpp", $cpp)

$inf = [IO.File]::ReadAllText("$PSScriptRoot\SoltstlanVDA.inf") -replace '\r?\n', "`r`n"
[IO.File]::WriteAllText("$stage\SoltstlanVDA.inf", $inf, [Text.Encoding]::Unicode)

$inc = "$sdk\Include\$kit"
$lib = "$sdk\Lib\$kit\um\x64"
$oldPath, $oldLib, $oldInclude = $env:PATH, $env:LIB, $env:INCLUDE
Push-Location -LiteralPath $work
try {
    $env:PATH = "$vc\bin\Hostx64\x64;$sdk\bin\$kit\x64;$oldPath"
    $env:INCLUDE = "$work;$vc\include;$inc\ucrt;$inc\shared;$inc\um;$inc\winrt;$sdk\Include\wdf\umdf\2.25;$inc\um\iddcx\1.10"
    $env:LIB = "$vc\lib\spectre\x64;$sdk\Lib\$kit\ucrt\x64;$lib;$sdk\Lib\wdf\umdf\x64\2.25;$lib\iddcx\1.10"
    & $cl /nologo /std:c++latest /utf-8 /W3 /O2 /MT /EHsc /LD /GS /guard:cf /Qspectre /DNDEBUG `
        /D_AMD64_ /DAMD64 /D_UNICODE /DUNICODE /D_ATL_NO_WIN_SUPPORT /D_WIN32_WINNT=0x0A00 `
        /DUMDF_DRIVER /DUMDF_USING_NTSTATUS /DUMDF_VERSION_MAJOR=2 /DUMDF_VERSION_MINOR=25 `
        /DIDDCX_VERSION_MAJOR=1 /DIDDCX_VERSION_MINOR=10 /DIDDCX_MINIMUM_VERSION_REQUIRED=4 `
        Driver.cpp /link /MACHINE:X64 /DYNAMICBASE /NXCOMPAT /GUARD:CF /EXPORT:FxDriverEntryUm `
        /OUT:package\SoltstlanVDA.dll /IMPLIB:SoltstlanVDA.lib WdfDriverStubUm.lib IddCxStub.lib `
        ntdll.lib OneCoreUAP.lib avrt.lib dxgi.lib d3d11.lib
    if ($LASTEXITCODE) { throw "Driver build failed ($LASTEXITCODE)" }
    & $infverif /w "$stage\SoltstlanVDA.inf"
    if ($LASTEXITCODE) { throw "InfVerif failed ($LASTEXITCODE)" }
    & $infverif /h "$stage\SoltstlanVDA.inf"
    if ($LASTEXITCODE) { throw "InfVerif hardware checks failed ($LASTEXITCODE)" }
    & $inf2cat "/driver:$stage" /os:10_NI_X64,10_GE_X64 /verbose
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath "$stage\soltstlanvda.cat")) { throw 'Inf2Cat failed' }
} finally {
    Pop-Location
    $env:PATH, $env:LIB, $env:INCLUDE = $oldPath, $oldLib, $oldInclude
}
