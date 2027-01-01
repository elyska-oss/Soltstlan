# TV and dummy plug on one Windows host

Use the TV for local play and a connected HDMI or DisplayPort dummy plug for Moonlight or Artemis. A dummy plug presents a monitor to Windows without a visible panel. This optional Windows x64 profile makes one of the two outputs the sole desktop. It requires a working Windows display driver and a capture-capable graphics path. The standard Soltstlan package needs no virtual display or virtual gamepad driver for this setup.

**Both outputs share one Windows session.** Anyone viewing the stream can see open windows. Switching back can expose those windows on the TV. Close sensitive content before setup and testing. Soltstlan observes the displays reported by Windows. A TV may remain detectable in standby. The host sends no TV power commands.

## Set up the two outputs

1. [Install the Windows host](../README.md#get-started-on-windows) and sign in to Windows. On a fresh install, **Launch on Startup** starts the service immediately and at boot. It runs the host in the active Windows session. For manual startup, open **Soltstlan** from Start.
2. Connect the TV and the plug. In **Windows Settings → System → Display**, show the desktop **only on the TV**. Keep the plug connected but inactive. Set your preferred TV resolution, refresh rate, HDR and audio. Check that you can restore the picture from the local keyboard or an independent console.
3. Quit any remote app or Desktop session and let Windows finish restoring the previous layout. Sign in to [the host web UI](https://localhost:47990) and open **Home → TV and dummy plug → Set up displays**. Use **Identify active displays** to see the number and Windows name on each active screen. The inactive plug cannot display an identification label.
4. Select **Local TV** and **Streaming dummy plug**. Compare models, connectors and the full IDs under **Device ID and display modes**. The host saves device IDs because Windows can renumber or reuse display names. If two IDs are ambiguous, check the cables and ports before continuing.
5. Choose a local recovery shortcut. The suggested combination is **Ctrl+Alt+Shift+T**. You can choose another letter A–Z or select **No shortcut**. Leave plug HDR off for the first test.
6. Choose **Test switching**. The TV briefly loses the desktop while the host tests the plug alone. After the desktop returns to the TV, check the picture and the selected IDs. Choose **Save this layout** within 15 seconds. Choose **Revert now** or let the host timer expire to discard the trial. Closing the browser does not confirm it.
7. Leave **Auto** selected. Check that the shortcut is registered. If another program owns it, choose another key under **Edit displays** and repeat the test. Turn off any per-app or per-client request for a virtual display. Pair a trusted client and grant **Launch** before trying **Desktop**. Start with a supported SDR mode.

Use the TV in its normal unrotated orientation with a progressive mode such as 1080p. The host declines a switch if it detects a rotated or interlaced TV mode it cannot restore. The test checks basic switching. It does not test every resolution, verify game audio or stream frames. The TV is expected to go dark during a successful stream.

## What happens during play

| Event | Host behavior |
| --- | --- |
| Idle with the TV available | The TV is the sole output. The host records changes to its desktop mode and known HDR state before switching away for a stream. |
| Pairing or opening the app list | These operations leave the desktop in place. |
| Authorized launch or resume in Auto | The host selects the bound plug, checks for a single active output, then probes and captures that device. A conflicting app or client virtual display request, an input-only session or an unsupported mode can prevent launch. |
| Another viewer joins | A compatible request shares the current mode. A conflicting request cannot reconfigure the display under an active viewer. |
| Last viewer disconnects | The plug stays active for a 15-second reconnect window. A compatible resume can reuse it. After expiry the host attempts to return to the TV without requiring the game to exit. |
| Client explicitly quits the app | Normal quit behavior can close the game. The host requests display restoration without waiting for the reconnect timer. |
| TV becomes available during streaming | The plug remains the intended output. Losing verification of the plug-only path stops the stream. |
| TV unavailable while idle | The host uses the bound plug if possible and tries to restore the TV when it reappears. A saved TV lock still blocks remote launches. |
| Plug missing or replaced | The host rejects capture when it cannot verify the saved plug. Check the connection or repeat setup with the new ID. If neither output is available, use the management page or an independent console. |

## Recover the picture or take over locally

- **Local keyboard.** Press the registered recovery shortcut on the host. This immediately requests a takeover, disconnects viewers and locks the TV without a confirmation dialog. The host must be running and the shortcut registered. A client shortcut is unsuitable for recovery.
- **System tray.** Choose **Switch to TV and lock**. Confirm if viewers are connected. Choose **Auto TV / streaming** to allow remote play again. These commands need the tray controls enabled.
- **Web UI.** Choose **Lock to TV** while idle or **Disconnect and switch to TV** during a stream or reconnect window. Confirm the interruption. If already locked, **Restore TV** retries restoration. Choose **Auto** to release the lock. The lock survives a host restart.
- **Phone on the trusted LAN.** This works only if you have already allowed [LAN management](configuration.md#origin_web_ui_allowed) and arranged appropriate firewall access. Management defaults to the host itself. Test access before relying on a phone for recovery.

A takeover stops remote viewing and input. It does not request a normal app quit. Some exclusive fullscreen games may need a relaunch after the switch. If the TV is unavailable, reconnect it and select the correct input. If Windows cannot activate it, use an independent console to check the display layout and graphics driver.

**Remove display profile** clears the saved pairing of outputs and the lock when idle. Standard display settings then apply again. Check the Windows desktop manually, particularly if the TV was disconnected. Removal does not uninstall drivers or change previously saved app and client preferences.

## Resolution, refresh rate and HDR

The home page separates **Requested stream**, **Desktop**, **Active signal** and **Capture source**. GPU scaling can make the signal resolution differ from desktop pixels. Inactive displays may expose only a preferred mode. Use the active display's details to check reported modes.

- Enable **Optimize game settings** in the client to request a desktop resolution change. Without it, the host uses the plug's active or preferred resolution. Refresh rate selection is independent. Existing [resolution](configuration.md#dd_resolution_option), [refresh rate](configuration.md#dd_refresh_rate_option), per-client mode overrides and [mode remapping](configuration.md#dd_mode_remapping) still apply.
- A whole-number request such as 60 Hz can match its corresponding fractional rate, such as 59.94 Hz. A fractional request is explicit. If Windows rejects a mode, choose one the plug supports or configure a mapping. Mapping a 120 fps request to a 60 Hz desktop limits the number of distinct desktop frames. The mapping does not renegotiate the stream.
- The plug defaults to SDR. Enable plug HDR only with compatible hardware, encoder and client settings. If an HDR launch fails, disable HDR in the client and retry in SDR. The host attempts to restore the TV's known Windows HDR state. Verify calibration, picture modes and GPU settings separately.

While enabled, the physical profile takes priority over **Headless Mode**, the configured display name and the standard display-device policy. It manages its own restore timer. See [configuration precedence](configuration.md#tv-and-dummy-plug). To use the **Virtual Display** app, first remove the physical profile and provide a [compatible virtual display driver](configuration.md#headless_mode).

## Sound and controllers

A TV's HDMI audio endpoint can disappear when the TV leaves the desktop. Test with sound playing before and after a real switch. Use an existing output that remains available with the plug active and configure [Audio Sink](configuration.md#audio_sink) if needed. A virtual sink can take precedence when host playback is disabled.

With audio streaming enabled, the host remembers the Windows console, multimedia and communications output defaults in memory before switching to the plug. It tries to restore them when returning to the TV, retrying for up to 15 seconds while HDMI reconnects. If a device stays unavailable or the host exits, check Windows sound settings manually.

The home page warns when it cannot find a working default console output during a stream. This check cannot establish that the game or client is audible. Video can continue silently. For intentional video-only use, disable [Stream Audio](configuration.md#stream_audio). [Steam audio driver installation](configuration.md#install_steam_audio_drivers) is enabled by default when local Steam is present and can be disabled separately. The display test does not install it.

A controller attached to the host works through Windows. The default Windows build omits remote gamepad emulation. Keyboard, mouse, touch and pen remain available with the corresponding client permissions. See the [optional ViGEm build](building-windows.md) if remote gamepads are required.

## Recovery data and diagnosis

The host stores the binding, TV preferences, shortcut and lock in `physical-display.json` in the [configuration directory](configuration.md#configuration). It writes recovery data before a trial. After interruption, the next host start attempts to restore the trial's TV layout. If the profile cannot be loaded, remote launches are blocked until the profile is repaired by a new test or removed. Use the authenticated home page to make changes. The [routing policy](../src/physical_display_policy.h) and [Windows display checks](../src/platform/windows/physical_outputs.cpp) describe the checks applied at runtime.

## Verification before relying on the setup

Start with the [Windows acceptance checklist](building-windows.md#windows-acceptance-checklist). Choose a resolution and refresh rate supported by the plug. During streaming, check the captured display in the management UI and confirm the client shows moving content from the plug. After the session ends, confirm Windows returns to the TV.

On the actual host, test both Moonlight and Artemis. Check TV-only startup, absent and standby TV cases, hotplug, explicit quit, reconnect on both sides of 15 seconds, local takeover, lock across restart, sleep and reboot. Verify denied capture after plug removal or an unsupported mode. Inspect the first frames after a switch for unexpected TV content. Check the TV's signal, HDR, calibration and audio after restoration. Keep an independent recovery method available during these tests.

See Microsoft's [EDID description](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/overriding-monitor-edids), [display path queries](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-querydisplayconfig) and [topology validation and changes](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setdisplayconfig).
