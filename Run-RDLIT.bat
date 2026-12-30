@echo off
setlocal
cd /d "%~dp0"
if not exist "%~dp0build-v061-tui\Release\RDLIT.exe" (
  echo RDLIT 0.6.1 TUI executable not found. Build it first using the instructions in README.txt.
  pause
  exit /b 1
)
"%~dp0build-v061-tui\Release\RDLIT.exe"
echo.
echo RDLIT 0.6.1 has closed. Press any key to close this window.
pause >nul
