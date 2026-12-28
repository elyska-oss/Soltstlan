InstallDirRegKey HKLM "Software\elyska-oss\Soltstlan" ""

; CPack extracts components before its EXTRA_PREINSTALL_COMMANDS hook.
; This hidden section runs first, including for silent installs with /D.
Section "-Check destination"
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
  nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "Stop-Service -Name SoltstlanService -ErrorAction Stop"'
  Pop $0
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

!macro SoltstlanInstall
  nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\install-service.bat""'
  Pop $0
  StrCmp $0 0 +2
    Abort "Could not register Soltstlan Service or prepare its configuration directory."

  ; Retained CPack selections must not re-enable a service an admin disabled.
  ReadRegDWORD $1 HKLM "SYSTEM\CurrentControlSet\Services\SoltstlanService" "Start"
  ${If} ${SectionIsSelected} ${autostart}
    ${If} $autostart_was_installed != 1
    ${OrIf} $1 == 2
      nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\autostart-service.bat""'
      Pop $0
    ${EndIf}
  ${ElseIf} $autostart_was_installed == 1
  ${AndIf} $1 == 2
    nsExec::ExecToLog '"$SYSDIR\sc.exe" config SoltstlanService start= demand'
    Pop $0
  ${EndIf}
  ${If} ${SectionIsSelected} ${firewall}
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\add-firewall-rule.bat""'
    Pop $0
    StrCmp $0 0 +2
      MessageBox MB_OK|MB_ICONEXCLAMATION "Firewall setup failed. Check your trusted subnets and run scripts\add-firewall-rule.bat as administrator." /SD IDOK
  ${ElseIf} $firewall_was_installed == 1
    !insertmacro SoltstlanRemoveFirewall
  ${EndIf}
  ${If} ${SectionIsSelected} ${gamepad}
  ${AndIfNot} ${Silent}
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\scripts\install-gamepad.ps1"'
    Pop $0
  ${EndIf}
!macroend

!macro SoltstlanUninstall
  !insertmacro SoltstlanRemoveFirewall
  nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\uninstall-service.bat""'
  Pop $0
  nsExec::ExecToLog '"$INSTDIR\soltstlan.exe" --restore-nvprefs-undo'
  Pop $0
  ; Leave configuration and machine-wide drivers in place.
!macroend

!macro SoltstlanShortcut
  SetOutPath "$INSTDIR"
  CreateShortCut "$SMPROGRAMS\$STARTMENU_FOLDER\Soltstlan.lnk" "$INSTDIR\soltstlan.exe" "--shortcut"
!macroend

!macro SoltstlanRemoveShortcut
  Delete "$SMPROGRAMS\$MUI_TEMP\Soltstlan.lnk"
!macroend
