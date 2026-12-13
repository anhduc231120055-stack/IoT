@echo off
chcp 65001 >nul
title IOT SMART LOCK - TELEGRAM GATEWAY
color 0A
cd /d "%~dp0"
if exist "C:\Users\Dell\AppData\Local\Programs\Python\Python312\python.exe" (
    "C:\Users\Dell\AppData\Local\Programs\Python\Python312\python.exe" -u telegram_gateway.py
) else (
    python -u telegram_gateway.py
)
echo.
echo [!] Gateway stopped.
pause
