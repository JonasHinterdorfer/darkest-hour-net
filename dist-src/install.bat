@echo off
rem Runs install.ps1 (see there for options). Double-click to install with questions.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
if "%~1"=="" pause
