@echo off
sc config SoltstlanService start= auto || exit /b 1
net start SoltstlanService
