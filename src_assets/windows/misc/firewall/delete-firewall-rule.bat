@echo off
setlocal
for %%I in ("%~dp0\..") do set "ROOT_DIR=%%~fI"
netsh advfirewall firewall delete rule name="Soltstlan" program="%ROOT_DIR%\soltstlan.exe"
