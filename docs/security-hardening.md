# Windows LAN security and upgrades

Use this guide to review the host before pairing a device or upgrading a Windows installation. For private reports, follow [SECURITY.md](../SECURITY.md).

## Trust boundary

The service runs the host as SYSTEM in the interactive session. Anyone able to change the installation tree, credentials, application definitions or preparation commands may influence privileged execution. Use the protected Program Files installation path and restrict administrative access. Keep the management password and paired-device private keys separate. A viewer can see and hear sensitive material, even without input permissions.

Pair only on a trusted network. Encrypted media does not hide discovery or every pairing message. Do not forward ports publicly. See the [upstream maintenance guide](upstream.md) for the source history and compatibility checks.

Keep `allow_elevated_commands = disabled` in `soltstlan.conf` unless elevated execution is necessary. Review all commands and the accounts that can edit them before allowing elevation. This setting and the paths `log_path`, `file_apps`, `credentials_file`, `file_state`, `pkey` and `cert` are local-only. The Web UI preserves them when saving other settings. Integrations can omit these keys or send their unchanged values. Changing a protected value or injecting a line break or NUL into a setting returns HTTP 400 without writing the file.

## Upgrading an existing host

1. Stop streaming. Back up the protected Soltstlan configuration and state securely. Keep any Apollo or Sunshine installation separate. Do not import another host's credentials, private keys, registry state or service definitions.
2. Review `%ProgramFiles%\Soltstlan\soltstlan-config\soltstlan.conf`. Explicit settings remain in force. Omitted keys, including defaults omitted by older versions of the UI, take the new defaults. Merge the [example](examples/soltstlan-lan.conf) selectively. Check command-line flags and router mappings separately.
3. Upgrade in the existing Soltstlan folder. The installer checks the registered service path and upgrades in place to avoid running older, broader firewall cleanup. Review any obsolete files and legacy firewall rules after upgrading. Verify the stored service path with `sc.exe qc SoltstlanService`. The executable path should include the quotes, for example `"C:\Program Files\Soltstlan\tools\soltstlansvc.exe"`. Check the start mode.
4. Start locally and browse to `https://127.0.0.1:47990` or the configured base port plus one. Review every paired device, especially the original first device. Existing explicit masks, including decimal strings and zero, survive upgrades. Records lacking a mask receive listing and viewing only. Malformed masks grant nothing. Missing device hook consent defaults to off. Review hooks before opting in. Invalid certificates are excluded. Multiple records for the same leaf collapse to one with access revoked. Remove and re-pair ambiguous devices. Test both clients before resuming normal use.

| Setting | Earlier default | New default | Operator impact |
| --- | --- | --- | --- |
| origin_web_ui_allowed | lan | pc | Only IPv4 loopback listens, even with dual-stack streaming. The request scope also covers first-run setup and static assets. LAN management requires deliberate UI and firewall choices. |
| lan_encryption_mode | 0 | 2 | Require encrypted RTSP setup, audio and video. |
| wan_encryption_mode | 1 | 2 | Same requirements on non-LAN routes, including some VPN addresses. |
| upnp | disabled | disabled | The router receives no automatic mapping request by default. Existing router mappings need separate review. |
| install_steam_audio_drivers | enabled | enabled | Installs the Microsoft-signed Steam Streaming Speakers driver from a local Steam installation when present for surround sound and host muting. Set to `disabled` to opt out. |

Empty or malformed encryption values cannot opt a new installation into compatibility mode. Upgrade older receivers before relaxing encryption. Mode 1 permits unencrypted streaming when the client cannot encrypt. Mode 0 disables video encryption. Restrict any compatibility exception to the trusted network that needs it and return to 2 when possible. Encryption adds CPU work and can affect frame pacing, latency, battery life and maximum throughput. Compare identical resolutions, frame rates and bitrates on both devices.

The Web UI only requests a restart after the host confirms a successful configuration write. If saving fails, check permissions, free space and the contents of the configuration file before restarting. A failed write can leave a partial file. Keep a protected backup.

## Administrator privacy

On a fresh Windows installation, the installer grants only SYSTEM and Administrators full access to the new `soltstlan-config\credentials` directory and its contents. The host saves the administrator record in `credentials\credentials.json` there. The Start menu shortcut reads the port from `soltstlan.conf` without accessing private keys. Keep the configuration readable by shortcut users and restrict write access to administrators.

Upgrades preserve existing directory permissions. Review them and any custom `credentials_file` path. Without an explicit path, the host prefers the separate administrator record. If that file is missing or contains an empty JSON object, the host keeps using any administrator record in `file_state` (normally `soltstlan_state.json`). Pairing data alone does not select this legacy location. An unreadable or incomplete record stops startup to prevent reopening initial setup. Protect any shared state file as carefully as the private key. The Web UI and `--creds` use the same location.

The host stores a salted PBKDF2-HMAC-SHA256 hash with 600,000 iterations. The first successful login with a legacy SHA-256 record upgrades it in place before starting a session. If the update fails, check file permissions and free space before retrying. A password change also generates a new salt.

Five consecutive failed logins pause new attempts for 30 seconds. Further failures after each pause increase the wait to 60 seconds, 120 seconds and then five minutes. The host tracks both the connecting IP and the single administrator account, so a pause can also affect other devices. HTTP 429 responses include the remaining seconds in `Retry-After`. Retrying during a pause does not extend it. A successful login or password change resets the counters.

Use a unique administrator password and a password manager. The Web UI no longer saves passwords in browser storage. On each page load it removes the old `soltstlan.login` entry without reading it. This only reaches the current browser profile and origin when storage is available. Visit the updated UI at each address previously used, including different hostnames and ports, or clear the corresponding site data manually. Review saved logins in the browser separately. Change any password that might have been exposed.

Choose **Log out** before leaving a shared computer. This revokes the administrator session on the host and expires its cookie. A new login, password change or host restart also invalidates the previous session. The maximum lifetime is 15 days. Closing a tab does not end the session. Paired clients and active streams are independent of administrator login.

Keep secrets out of command lines, configuration values and application output. The host omits configuration dumps and command lines from its own logs. Debug and verbose levels can still include client names, device IDs and network addresses. Hardware and failure diagnostics can identify a machine. Review every file before sharing it. Programs and scripts can produce their own logs.

### Retiring a Windows host

1. Log out, clear the relevant browser site data, stop streaming and uninstall Soltstlan. Confirm that the host and service have stopped. Ordinary and silent uninstalls retain data for reinstallation.
2. If you no longer need this host, review its [state files](architecture.md#startup-and-state) before removing them. The default directory is `%ProgramFiles%\Soltstlan\soltstlan-config`. It contains the host identity, private key, administrator credential state, pairings, applications and display settings. Losing this identity requires pairing clients again.
3. Review `soltstlan.log`, rotated logs `soltstlan.log.1` through `soltstlan.log.5` (and any legacy `soltstlan.log.backup`), plus `soltstlan-service.log` (and its `.1` through `.5` rotated logs) in the configuration directory and any legacy `soltstlan-service.log` in the service temporary directory (usually `%SystemRoot%\Temp`). Check custom file paths, application output, exported diagnostics and backups separately. Older logs can contain full commands and secrets. Rotate any exposed credentials or tokens.
4. Remove only data you have confirmed belongs to this retired host. Leave other installations, shared drivers and shared certificates intact.

## Permission matrix

| Action | Required authority | Newly paired |
| --- | --- | --- |
| List applications and assets | List, View or Launch | Yes |
| Join or resume an existing stream | View or Launch | Yes |
| Start a new application or input-only session with no active app | Launch | No |
| Terminate by ID, UUID or cancel | Launch | No |
| Keyboard and Unicode, mouse, controller, touch, pen | Streaming grant plus each corresponding input bit | No |
| Read or write clipboard | Active device stream and the corresponding direction bit | No |
| Execute a configured server command | Streaming grant and Server Commands | No |
| Run per-client preparation or undo hooks | Administrator-defined commands, device and application opt-in | No |
| Manage pairings and configuration | Separate authenticated administrator session | No |

All clients, including the first, receive `0x03000000` (List and View). Use the PIN page to grant only what is needed. Launch retains Apollo's combined start and stop semantics and implies View and List. Hidden file-transfer flags remain reserved. When granting all effective capabilities, the UI requests confirmation and the update API requires `confirm_full_access: true`. Administrator-defined hooks can run with service privileges.

Pair one device at a time and verify the address before approving its PIN. A pending request expires after two minutes. If pairing fails, initiate a fresh exchange. Management integrations must read authenticated `GET /api/pin`, confirm the returned address with the operator and supply its `request_id` with the PIN and name in `POST /api/pin`. Moonlight and Artemis wire messages are unchanged.

Saving a device edit drops its existing streams and invalidates earlier HTTPS identities, queued grants and pending stream admission. Reconnect for new permissions. Removing a pairing also removes trust. Removing the last device or all devices terminates the current application. A stale setup slot may remain occupied until timeout. Already started operations and disconnect cleanup hooks may finish. Pairing changes and password changes share a file lock within the host process. Stop the host before editing state externally or changing credentials from the command line. If saving fails, fix storage permissions or space and verify the persisted device list before restart. The on-disk state may still reflect earlier grants.

## Windows firewall and VPN

The installer targets only `soltstlan.exe` on the Private profile. Default remote scope is `LocalSubnet`. The base port is 47989. TCP uses offsets −5, 0 and +21 for HTTPS, HTTP and RTSP. UDP uses +9, +10 and +11 for video, control and audio. No rule is added for the management port, a public profile or router forwarding.

After a port change, run `scripts\add-firewall-rule.bat` as administrator from the installation directory. It reads the first configured base port. For persistent LAN or VPN scope, put one trusted IPv4 or IPv6 CIDR per line in the protected `soltstlan-config\firewall-subnets.txt`. Include `LocalSubnet` explicitly if also desired. Use narrow peer prefixes and check the VPN adapter's actual profile. A Public adapter stays blocked by these rules. Use a trusted VPN and explicit routing, and add the host manually if discovery does not traverse the VPN.

For a one-time override in elevated PowerShell, substitute your own subnet and effective port. This replaces the managed scope until the next install or refresh.

```powershell
.\scripts\firewall.ps1 -BasePort 50000 -TrustedSubnet '10.23.0.0/24','fd00:23::/64'
```

The installer checks the rule name, group `Soltstlan.Managed.Streaming.v1` and program path. It refreshes only the managed pair. Removal uses the same ownership checks. Keep custom rules under separate names. Legacy display-name-only rules lack proof of ownership and may still allow wider access. Review those manually. Older uninstallers may have their own broader cleanup behavior. Back up custom rules before invoking a legacy uninstaller. Do not remove another host's rules.

## Drivers and build inputs

Core streaming works with a physical display independently of driver provisioning. Standard builds offer an optional [SudoVDA inventory component](building-windows.md#optional-sudovda-inventory-and-driver-policy). No matched production-signed package is approved. Installation is blocked until source and signing review, including catalog membership and pinned hashes. The manager never imports a root or publisher certificate or deletes shared resources. A future approved installation would record pre-existing state, digest and post-install inventory. Only its own inventory receipt can be removed on request.

The separate [private SoltstlanVDA kit](virtual-display-testing.md) uses a different hardware ID and test certificate. Explicit approval adds trust on the entire test computer. Treat the unsigned installer, its source and its independent checksums as privileged inputs. Keep private test builds off production and public release channels.

See the [dependency inventory and release record procedure](third-party.md) and [security update process](../SECURITY.md). Dependency review and signed distribution remain maintainer responsibilities.

## Verify an installation

- Check that only the intended clients can reach the streaming ports. Inspect legacy firewall rules, VPN routes and any policy applied by the network administrator.
- On a trusted LAN, test Moonlight and Artemis separately. Confirm the displayed address, default denial of launch, individual grants, encrypted video and audio, reconnect and revocation. Restart the host and check that the changes persist.
- Use the [Windows acceptance checklist](building-windows.md#windows-acceptance-checklist) for release candidates. Verify display restoration and audio with the actual hardware.
- Check the [log locations and retained data](#administrator-privacy). Remove sensitive details before sharing diagnostics.
