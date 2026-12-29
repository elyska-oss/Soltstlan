InstallDirRegKey HKLM "Software\elyska-oss\Soltstlan" ""
Var restart_host
!include "FileFunc.nsh"

; CPack has restored the recorded component choices. On upgrade use the real
; service setting, including manual or disabled modes set outside the installer.
!macro SoltstlanInitAutostart
  ClearErrors
  ReadRegDWORD $1 HKLM "SYSTEM\CurrentControlSet\Services\SoltstlanService" "Start"
  ${IfNot} ${Errors}
    ${If} $1 == 2
      !insertmacro SelectSection ${autostart}
    ${Else}
      !insertmacro UnselectSection ${autostart}
    ${EndIf}
  ${EndIf}
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/AUTOSTART=" $1
  ${IfNot} ${Errors}
    ${If} $1 == "0"
      !insertmacro UnselectSection ${autostart}
    ${ElseIf} $1 == "1"
      !insertmacro SelectSection ${autostart}
    ${Else}
      SetErrorLevel 87
      Abort "Use /AUTOSTART=0 or /AUTOSTART=1"
    ${EndIf}
  ${EndIf}
  ClearErrors
  !insertmacro LoadSectionSelectedIntoVar autostart autostart_selected
!macroend

!ifdef SOLTSTLAN_PRIVATE_DISPLAY
  !define VDA_PIN "7540e713c10dd84d0fa8b5bdc89d237245e8f22bb0e7ad4f42ffc2b75ec58fc8"
  ; MSYS2 ships a native x64 NSIS stub. Other makensis builds use WOW64.
  !if ${NSIS_PTR_SIZE} == 8
    !define VDA_PS "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe"
  !else
    !define VDA_PS "$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
  !endif
  Var vda_approved
  Var vda_headless
  Var vda_result
!endif

; CPack extracts components before its EXTRA_PREINSTALL_COMMANDS hook.
; This hidden section runs first, including for silent installs with /D.
Section "-Check destination"
  StrCpy $restart_host 0
!ifdef SOLTSTLAN_PRIVATE_DISPLAY
  StrCpy $vda_result 0
  StrCpy $vda_headless ""
  ; Retained component selections alone never authorize machine trust.
  StrCpy $vda_approved 0
  ${If} ${Silent}
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/ACCEPTVDA=" $1
    ${IfNot} ${Errors}
      ${If} $1 != "${VDA_PIN}"
        SetErrorLevel 87
        Abort "Invalid display certificate SHA-256"
      ${EndIf}
      StrCpy $vda_approved 1
    ${EndIf}
    ClearErrors
    ${GetOptions} $0 "/HEADLESS=" $1
    ${IfNot} ${Errors}
      ${If} $1 != "1"
      ${OrIf} $vda_approved != 1
        SetErrorLevel 87
        Abort "Use /HEADLESS=1 only with explicit display driver approval"
      ${EndIf}
      StrCpy $vda_headless "-EnableForNewConfig"
    ${EndIf}
    ClearErrors
  ${EndIf}
!endif
  IfFileExists "$INSTDIR\sunshine.exe" conflict
  IfFileExists "$INSTDIR\apollo.exe" conflict
  IfFileExists "$INSTDIR\tools\sunshinesvc.exe" conflict
  IfFileExists "$INSTDIR\sunshine.conf" conflict
  IfFileExists "$INSTDIR\config\sunshine.conf" conflict
  IfFileExists "$INSTDIR\config\sunshine_state.json" conflict
  ; Refuse relocation over an active installation or a foreign service.
  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Soltstlan" "UninstallString"
  StrCmp $0 "" check_service
  StrCmp $0 '"$INSTDIR\Uninstall-Soltstlan.exe"' check_service wrong_path
check_service:
  ReadRegStr $0 HKLM "SYSTEM\CurrentControlSet\Services\SoltstlanService" "ImagePath"
  StrCmp $0 "" done
  StrCmp $0 '"$INSTDIR\tools\soltstlansvc.exe"' stop_service
  StrCmp $0 "$INSTDIR\tools\soltstlansvc.exe" stop_service wrong_path
stop_service:
  ; Capture the original state before replacing the service binary.
  nsExec::ExecToStack '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "$$running = (Get-Service SoltstlanService -ErrorAction Stop).Status -eq 4; Stop-Service -Name SoltstlanService -ErrorAction Stop -WarningAction SilentlyContinue; [Console]::Write([int]$$running)"'
  Pop $0
  Pop $restart_host
  StrCmp $0 0 done
  Abort "Could not stop Soltstlan Service for the upgrade."
wrong_path:
  MessageBox MB_OK|MB_ICONSTOP "Upgrade in the existing Soltstlan folder. Check the registered service path." /SD IDOK
  Abort
conflict:
  MessageBox MB_OK|MB_ICONSTOP "Choose a separate folder for Soltstlan. This folder contains an Apollo or Sunshine installation." /SD IDOK
  Abort
done:
SectionEnd

!macro SoltstlanRemoveFirewall
  IfFileExists "$INSTDIR\scripts\delete-firewall-rule.bat" 0 +5
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\delete-firewall-rule.bat""'
    Pop $0
    StrCmp $0 0 +2
      MessageBox MB_OK|MB_ICONEXCLAMATION "Could not remove managed firewall rules. Review the Soltstlan.Managed.Streaming.v1 group." /SD IDOK
!macroend

!ifdef SOLTSTLAN_PRIVATE_DISPLAY
!macro SoltstlanDisplayCommand Arguments
  nsExec::ExecToStack '"${VDA_PS}" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File "$INSTDIR\virtual-display\manage.ps1" ${Arguments}'
  Pop $0
  Pop $1
  DetailPrint "$1"
  ${If} $0 != 0
  ${AndIf} $0 != 3010
    FileOpen $2 "$INSTDIR\soltstlan-config\virtual-display-setup.log" a
    ${IfNot} ${Errors}
      FileSeek $2 0 END
      FileWrite $2 "$0 $1$\r$\n"
      FileClose $2
    ${EndIf}
    ClearErrors
  ${EndIf}
!macroend

!macro SoltstlanInstallDisplay
  ${IfNot} ${Silent}
  ${AndIf} ${SectionIsSelected} ${virtualdisplay}
    MessageBox MB_YESNO|MB_DEFBUTTON2|MB_ICONEXCLAMATION "Install the private virtual display driver?$\r$\n$\r$\nThis trusts a self-signed code signing certificate for the entire computer in LocalMachine Root and TrustedPublisher. It can authorize other code signed with this key. Only approve on a trusted test PC.$\r$\n$\r$\nSoltstlan Virtual Display (Test Only)$\r$\nSHA-256 $\r$\n${VDA_PIN}$\r$\n$\r$\nNo keeps ordinary streaming without changing trust." /SD IDNO IDNO +2
    StrCpy $vda_approved 1
    ${If} $vda_approved == 1
      MessageBox MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION "Use virtual desktops by default for a new configuration? No keeps physical display capture. Existing settings are preserved." /SD IDNO IDNO +2
      StrCpy $vda_headless "-EnableForNewConfig"
    ${EndIf}
  ${EndIf}
  ${If} $vda_approved == 1
    !insertmacro SoltstlanDisplayCommand "-Action Install -AcceptCertificateSHA256 ${VDA_PIN} $vda_headless"
    StrCpy $vda_result $0
    ${If} $0 == 3010
      SetRebootFlag true
      SetErrorLevel 3010
    ${ElseIf} $0 != 0
      MessageBox MB_OK|MB_ICONEXCLAMATION "Virtual display setup failed ($0). Check setup details. Code 10 means an existing or conflicting adapter. Code 12 requires Windows 11 x64 build 22621+. Soltstlan remains installed. Run setup again to repair." /SD IDOK
    ${EndIf}
  ${EndIf}
!macroend

!macro SoltstlanRemoveDisplay
  StrCpy $vda_approved 0
  ${If} ${Silent}
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} $0 "/REMOVEVDA=" $1
    ${IfNot} ${Errors}
    ${AndIf} $1 == "${VDA_PIN}"
      StrCpy $vda_approved 1
    ${EndIf}
    ClearErrors
  ${Else}
    SetRegView 64
    ReadRegStr $0 HKLM "SOFTWARE\Soltstlan\VirtualDisplayInstaller" "Receipt"
    ReadRegStr $1 HKLM "SOFTWARE\Soltstlan\VirtualDisplayTrust" "Root"
    ReadRegStr $2 HKLM "SOFTWARE\Soltstlan\VirtualDisplayTrust" "TrustedPublisher"
    SetRegView lastused
    ${If} $0 != ""
    ${OrIf} $1 != ""
    ${OrIf} $2 != ""
      MessageBox MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION "Also remove the managed virtual display device, driver package and machine-wide test certificate entries added by this installer? No retains them for future use. Existing external installations are preserved." /SD IDNO IDNO +2
      StrCpy $vda_approved 1
    ${EndIf}
  ${EndIf}
  ${If} $vda_approved == 1
    !insertmacro SoltstlanDisplayCommand "-Action Remove -RemoveOwned"
    ${If} $0 != 0
      MessageBox MB_OK|MB_ICONEXCLAMATION "Display cleanup incomplete ($0). Setup retained the maintenance tools. Check for conflicting devices, restart if code 3010 and retry removal." /SD IDOK
      ${If} $0 == 3010
        SetErrorLevel 3010
      ${Else}
        SetErrorLevel 1
      ${EndIf}
      Abort "Display removal incomplete"
    ${EndIf}
  ${EndIf}
!macroend
!endif

!macro SoltstlanInstall
  nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\install-service.bat""'
  Pop $0
  StrCmp $0 0 +2
    Abort "Could not register Soltstlan Service or prepare its configuration directory."

!ifdef SOLTSTLAN_PRIVATE_DISPLAY
  !insertmacro SoltstlanInstallDisplay
!endif
  ; install-service.bat registers new services as manual and leaves an
  ; existing start mode alone. Only change it when the selection differs.
  ClearErrors
  ReadRegDWORD $1 HKLM "SYSTEM\CurrentControlSet\Services\SoltstlanService" "Start"
  IfErrors 0 +2
    Abort "Could not read Soltstlan Service startup mode."
  ${If} ${SectionIsSelected} ${autostart}
    ${If} $1 != 2
      nsExec::ExecToLog '"$SYSDIR\sc.exe" config SoltstlanService start= auto'
      Pop $0
      StrCmp $0 0 +2
        Abort "Could not enable Soltstlan Service at startup."
      StrCpy $restart_host 1
    ${EndIf}
  ${ElseIf} $1 == 2
    nsExec::ExecToLog '"$SYSDIR\sc.exe" config SoltstlanService start= demand'
    Pop $0
    StrCmp $0 0 +2
      Abort "Could not set Soltstlan Service to manual startup."
  ${EndIf}
  ${If} ${SectionIsSelected} ${firewall}
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\add-firewall-rule.bat""'
    Pop $0
    StrCmp $0 0 +2
      MessageBox MB_OK|MB_ICONEXCLAMATION "Firewall setup failed. Check your trusted subnets and run scripts\add-firewall-rule.bat as administrator." /SD IDOK
  ${ElseIf} $firewall_was_installed == 1
    !insertmacro SoltstlanRemoveFirewall
  ${EndIf}
!ifdef SOLTSTLAN_ENABLE_VIGEM
  ${If} ${SectionIsSelected} ${gamepad}
  ${AndIfNot} ${Silent}
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\scripts\install-gamepad.ps1"'
    Pop $0
  ${EndIf}
!endif
  ; An in-place upgrade must also resume a previously running manual service.
  ReadRegDWORD $1 HKLM "SYSTEM\CurrentControlSet\Services\SoltstlanService" "Start"
  ${If} $restart_host == 1
  ${AndIf} $1 != 4
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "Start-Service -Name SoltstlanService -ErrorAction Stop"'
    Pop $0
    StrCmp $0 0 +2
      Abort "Could not start Soltstlan Service."
  ${EndIf}
!ifdef SOLTSTLAN_PRIVATE_DISPLAY
  ; Finish the ordinary installation even if the optional operation failed.
  ${If} $vda_result != 0
  ${AndIf} $vda_result != 3010
    SetErrorLevel 1
    Abort "Virtual display setup failed ($vda_result)"
  ${EndIf}
!endif
!macroend

!macro SoltstlanUninstall
  !insertmacro SoltstlanRemoveFirewall
  nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\uninstall-service.bat""'
  Pop $0
  ; Launching the host would create settings even on a never-started install.
  ReadEnvStr $0 "ProgramData"
  IfFileExists "$0\Soltstlan\nvprefs_undo.json" 0 +3
    nsExec::ExecToLog '"$INSTDIR\soltstlan.exe" --restore-nvprefs-undo'
    Pop $0
!ifdef SOLTSTLAN_PRIVATE_DISPLAY
  !insertmacro SoltstlanRemoveDisplay
!endif
  ; Preserve configuration and all shared drivers.
  ${IfNot} ${Silent}
  ${AndIf} ${FileExists} "$INSTDIR\soltstlan-config\*.*"
    MessageBox MB_OK|MB_ICONINFORMATION "Soltstlan keeps settings, credentials, pairings and logs in $INSTDIR\soltstlan-config for reinstallation.$\r$\n$\r$\nBefore transferring this PC, review that folder, the service log in the Windows temporary directory and browser site data." /SD IDOK
  ${EndIf}
!macroend

!macro SoltstlanShortcut
  SetOutPath "$INSTDIR"
  CreateShortCut "$SMPROGRAMS\$STARTMENU_FOLDER\Soltstlan.lnk" "$INSTDIR\soltstlan.exe" "--shortcut"
!macroend

!macro SoltstlanRemoveShortcut
  Delete "$SMPROGRAMS\$MUI_TEMP\Soltstlan.lnk"
!macroend
