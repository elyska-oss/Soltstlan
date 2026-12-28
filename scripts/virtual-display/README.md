# SoltstlanVDA test package

This standalone UMDF 2.25 / IddCx build targets Windows 11 x64 starting at build 22621. It is for private evaluation only. The self-signed certificate has the code signing EKU and no trusted timestamp. It establishes no public publisher identity. The standalone build and signing steps below make no device or certificate store changes. The [private NSIS variant](../../docs/virtual-display-testing.md) adds a separate, administrator-approved installation and removal path. Standard Windows builds exclude this kit.

## Device identity

The test adapter uses hardware ID `Root\Soltstlan\SoltstlanVDA`, its own DLL, service, group and `HKLM\SOFTWARE\Soltstlan\SoltstlanVDA` settings. It uses the Windows 11 [WUDFRd reflector](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/adding-the-reflector) and runs from the driver store. Device access is restricted to SYSTEM and elevated administrators. An unelevated desktop host may be unable to open the device.

The host discovers the SudoVDA interface GUID and uses protocol 0.2.1. It prefers the Soltstlan hardware ID. The private installer refuses conflicting devices, including existing SudoVDA interfaces. Use a clean test guest. The standalone kit contains no device creation utility. The private installer builds its own [SetupAPI helper](../../tools/virtual_display.cpp).

## Build on Windows

Use a clean x64 build shell with MSVC v143, x64 Spectre libraries and matching Windows SDK and WDK 10.0.26100.0. The tested compiler was 19.44.35230 with SDK and WDK NuGet package versions 10.0.26100.6584. Use the default kit directory layout, or supply `-VcRoot` and `-KitsRoot` explicitly. The script expects an unused output directory and checks each upstream input by SHA-256 before compiling. Run from the Soltstlan repository root in PowerShell.

```powershell
git clone --no-checkout https://github.com/SudoMaker/SudoVDA.git ../SudoVDA
git -C ../SudoVDA -c core.autocrlf=false archive --format=tar -o ../vda.tar a4b09fa2aa731a964d0cb5d139cb1e6240e4da12
New-Item -Type Directory ../vda-src
tar.exe -xf ../vda.tar -C ../vda-src
./scripts/virtual-display/build.ps1 -Source ../vda-src -Output ../vda-build
```

The build runs InfVerif and Inf2Cat. Only the three files in `../vda-build/package` are inputs to the signer. The catalog uses the Windows Authenticode digest of the DLL, which excludes its certificate table. The signing step checks catalog membership again after embedding the DLL signature.

## Sign and verify on an isolated Linux signing machine

Use Python 3.10+, Linux with memfd and procfs, OpenSSL 3 and osslsigncode 2.9. Review the source and the unsigned files first. Keep this operation separate from PR builds. Copy only the package directory from the build guest. Use a private parent directory and a fresh output path.

```sh
python3 tests/security/virtual-display.py ../vda-build/package
python3 scripts/virtual-display/test-sign.py sign ../vda-build/package ../vda-signed
python3 scripts/virtual-display/test-sign.py verify ../vda-signed "$EXPECTED_CERT_SHA256"
```

For verification, use the SHA-256 fingerprint recorded independently at signing time. Without an explicit identity the signer creates a disposable RSA-3072 key and a 365-day test certificate. Keep the public DER certificate alongside the three driver files. The signer never uses this identity for applications.

### Reuse a private test identity across updates

On a dedicated signing host with [systemd-creds user credentials](https://manpages.debian.org/trixie/systemd/systemd-creds.1.en.html), initialize the driver identity once outside any repository. The following was tested on Debian 13 with systemd 257.

```sh
umask 077
identity="$HOME/.local/share/soltstlan/signing/display-v1"
mkdir -p "$(dirname "$identity")"
python3 scripts/virtual-display/test-sign.py init "$identity"
```

Record the printed SHA-256 fingerprint separately. The initialization command refuses to replace an existing directory. The 1,826-day certificate is public. The encrypted key is bound to this host and user. The credential service can initialize a machine secret on first use. A process running as this user can also request decryption. Protect the signing account and keep unreviewed code off this host. Copying the encrypted file alone to another machine does not provide recovery. Plan a protected backup before replacing the host or account. Loss of the key requires a new identity.

For every approved build, supply both the identity path and the previously recorded certificate fingerprint. The private key is decrypted into an anonymous descriptor for the signing process. Never copy the identity directory to a guest, archive or CI job.

```sh
python3 tests/security/virtual-display.py ../vda-build/package --identity
python3 scripts/virtual-display/test-sign.py sign ../vda-build/package ../vda-signed \
  --identity "$identity" --fingerprint "$EXPECTED_CERT_SHA256"
python3 scripts/virtual-display/test-sign.py verify ../vda-signed "$EXPECTED_CERT_SHA256"
```

The identity test uses its own temporary credential. An incorrect pin or unreadable credential aborts signing. There is no fallback to another key. Each new INF version needs a fresh catalog and signature. Previous packages can be verified using their original pins even after the INF version changes.

## Windows validation and limitations

In an SDK/WDK command prompt use the following read-only checks against the final signed files.

```powershell
InfVerif.exe /w ../vda-signed/SoltstlanVDA.inf
Inf2Cat.exe "/driver:$(Resolve-Path ../vda-signed)" /os:10_NI_X64,10_GE_X64 /nocat
signtool.exe verify /pa /v /hash SHA256 /c ../vda-signed/soltstlanvda.cat ../vda-signed/SoltstlanVDA.dll
signtool.exe verify /pa /v /hash SHA256 /c ../vda-signed/soltstlanvda.cat ../vda-signed/SoltstlanVDA.inf
```

On a clean machine SignTool can identify both catalog members and still fail with an untrusted root. Treat that result as a failed Windows trust check. Offline integrity checks do not demonstrate Windows installation, driver loading, adapter selection, frame capture or streaming. Do not change system trust or disable Windows verification as part of this build.

## Provenance

The driver is derived from [SudoMaker/SudoVDA](https://github.com/SudoMaker/SudoVDA/tree/a4b09fa2aa731a964d0cb5d139cb1e6240e4da12). The build adapts the configuration path and diagnostic names in a private copy of Driver.cpp and supplies a separate INF. Preserve the [upstream notices](https://github.com/SudoMaker/SudoVDA/blob/a4b09fa2aa731a964d0cb5d139cb1e6240e4da12/README.md#license), Microsoft copyright and [sample license](https://github.com/microsoft/Windows-driver-samples/blob/main/LICENSE). Review all contributions and distribution terms before considering any external release.
