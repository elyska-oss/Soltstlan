@echo off
sc qc SoltstlanService >nul 2>&1 || exit /b 0
net stop SoltstlanService
sc delete SoltstlanService
