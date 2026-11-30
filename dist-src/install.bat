@echo off
rem Install or remove dhnet in a Darkest Hour folder (Windows).
rem   install.bat "C:\GOG Games\Darkest Hour"              install
rem   install.bat /uninstall "C:\GOG Games\Darkest Hour"   remove
setlocal
set SUPPORTED=7a1ae8bb802377b6c9ec808f420ace58475d1816464390422cf97ad450a51eb4
set MODE=install
if /i "%~1"=="/uninstall" (set MODE=uninstall& shift)
set GAME=%~1
if "%GAME%"=="" (echo usage: install.bat [/uninstall] GAME_DIR& exit /b 1)
if not exist "%GAME%\Darkest Hour.exe" (echo No "Darkest Hour.exe" in %GAME%& exit /b 1)
if "%MODE%"=="uninstall" (
  del /q "%GAME%\dhnet.dll" "%GAME%\Darkest Hour.exe.manifest" 2>nul
  echo Removed dhnet. dhnet.ini and dhnet.log were kept.
  exit /b 0
)
for /f "skip=1 tokens=*" %%h in ('certutil -hashfile "%GAME%\Darkest Hour.exe" SHA256 ^| findstr /v ":"') do (set HASH=%%h& goto gothash)
:gothash
set HASH=%HASH: =%
if /i not "%HASH%"=="%SUPPORTED%" (echo This Darkest Hour.exe is not the tested GOG 1.05.2 build ^(%HASH%^). Not installing.& exit /b 1)
copy /y "%~dp0dhnet.dll" "%GAME%\" >nul
copy /y "%~dp0Darkest Hour.exe.manifest" "%GAME%\" >nul
if not exist "%GAME%\dhnet.ini" copy "%~dp0dhnet.ini" "%GAME%\" >nul
rem Windows may cache the old activation context: touching the exe makes it re-read the manifest.
copy /b "%GAME%\Darkest Hour.exe"+,, "%GAME%\Darkest Hour.exe" >nul
echo Installed. Start the game as usual.
