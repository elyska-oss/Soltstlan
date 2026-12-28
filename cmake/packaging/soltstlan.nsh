; CPack extracts components before its EXTRA_PREINSTALL_COMMANDS hook.
; This hidden section runs first, including for silent installs with /D.
Section "-Check destination"
  IfFileExists "$INSTDIR\sunshine.exe" conflict
  IfFileExists "$INSTDIR\apollo.exe" conflict
  IfFileExists "$INSTDIR\tools\sunshinesvc.exe" conflict
  IfFileExists "$INSTDIR\sunshine.conf" conflict
  IfFileExists "$INSTDIR\config\sunshine.conf" conflict
  IfFileExists "$INSTDIR\config\sunshine_state.json" conflict
  Goto done
conflict:
  MessageBox MB_OK|MB_ICONSTOP "Choose a separate folder for Soltstlan. This folder contains an Apollo or Sunshine installation." /SD IDOK
  Abort
done:
SectionEnd

!macro SoltstlanInstall
  nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\install-service.bat""'
  Pop $0
  StrCmp $0 0 +2
    Abort "Could not register Soltstlan Service or prepare its configuration directory."

  ${If} ${SectionIsSelected} ${autostart}
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\autostart-service.bat""'
    Pop $0
  ${EndIf}
  ${If} ${SectionIsSelected} ${firewall}
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\add-firewall-rule.bat""'
    Pop $0
  ${EndIf}
  ${If} ${SectionIsSelected} ${gamepad}
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\scripts\install-gamepad.ps1"'
    Pop $0
  ${EndIf}
!macroend

!macro SoltstlanUninstall
  IfFileExists "$INSTDIR\scripts\delete-firewall-rule.bat" 0 +3
    nsExec::ExecToLog '"$SYSDIR\cmd.exe" /D /C ""$INSTDIR\scripts\delete-firewall-rule.bat""'
    Pop $0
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
