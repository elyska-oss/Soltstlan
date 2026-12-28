@echo off
setlocal
for %%I in ("%~dp0\..") do set "ROOT_DIR=%%~fI"
call "%~dp0delete-firewall-rule.bat"
for %%P in (tcp udp) do (
    netsh advfirewall firewall add rule name="Soltstlan" dir=in action=allow protocol=%%P program="%ROOT_DIR%\soltstlan.exe" profile=private remoteip=localsubnet enable=yes || exit /b 1
)
