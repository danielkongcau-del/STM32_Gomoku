@echo off
setlocal

set "PROJECT_ROOT=%~dp0"
set "HOST_APP=%PROJECT_ROOT%HostApp"
set "PANEL=%HOST_APP%\tools\gomoku_ai_panel.py"
set "PYTHONW=%USERPROFILE%\anaconda3\pythonw.exe"
set "PYTHONDONTWRITEBYTECODE=1"

if exist "%PYTHONW%" goto launch

for %%P in (pythonw.exe) do (
    set "PYTHONW=%%~$PATH:P"
)

if not exist "%PYTHONW%" (
    echo pythonw.exe was not found.
    echo Please install Python or update PYTHONW in this bat file.
    pause
    exit /b 1
)

:launch
cd /d "%HOST_APP%"
start "" "%PYTHONW%" "%PANEL%"
exit /b 0
