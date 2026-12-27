@echo off
setlocal
set "BOOT_PYTHON=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
if exist "%BOOT_PYTHON%" (
    "%BOOT_PYTHON%" -B "%~dp0boot_log_server.py"
) else (
    py -3 -B "%~dp0boot_log_server.py"
)
if errorlevel 1 pause
