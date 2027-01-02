@echo off
setlocal
title RDLIT 0.7.0
cd /d "%~dp0"
set "RDLIT_EXE=%~dp0build-v061-tui\Release\RDLIT.exe"
if not exist "%RDLIT_EXE%" (
  echo RDLIT 0.7.0 executable not found.
  echo Extract the complete release ZIP without changing its folder structure.
  pause
  exit /b 1
)
"%RDLIT_EXE%"
if errorlevel 1 (
  echo.
  echo RDLIT closed with an error.
  pause
)
