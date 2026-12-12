@echo off
title ViceMP Server v3.0 PRO - GTA VI
cd /d "%~dp0"
echo ============================================================
echo   Iniciando ViceMP_Server.exe v3.0 PRO + Painel Web :8080
echo ============================================================
start "" cmd /c "timeout /t 2 /nobreak >nul && start http://localhost:8080"
ViceMP_Server.exe
pause
