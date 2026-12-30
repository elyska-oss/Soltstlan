@echo off
setlocal
for %%I in ("%~dp0\..") do set "ROOT_DIR=%%~fI"
set "SERVICE_NAME=SoltstlanService"
set "SERVICE_BIN=%ROOT_DIR%\tools\soltstlansvc.exe"
set "CREDENTIALS=%ROOT_DIR%\soltstlan-config\credentials"

rem Prepare only our own new credentials folder. Leave existing keys and ACLs intact.
if not exist "%CREDENTIALS%\" (
    mkdir "%CREDENTIALS%" || exit /b 1
    icacls "%CREDENTIALS%" /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)(F)" "*S-1-5-32-544:(OI)(CI)(F)" || (
        rem Do not treat a failed first attempt as an already protected folder on retry.
        rmdir "%CREDENTIALS%"
        exit /b 1
    )
)

sc qc %SERVICE_NAME% >nul 2>&1
if errorlevel 1 (
    sc create %SERVICE_NAME% binPath= "\"%SERVICE_BIN%\"" start= demand DisplayName= "Soltstlan Service" || exit /b 1
) else (
    net stop %SERVICE_NAME% >nul 2>&1
    sc config %SERVICE_NAME% binPath= "\"%SERVICE_BIN%\"" DisplayName= "Soltstlan Service" || exit /b 1
)
sc description %SERVICE_NAME% "Soltstlan streams games and desktops to Moonlight and Artemis on your LAN."
