@echo off
rem Runs once at the end of the unattended Windows install (dockur copies this folder to C:\OEM).
rem DirectPlay (Legacy Components) is only needed for the stock-game baseline; dhnet does not use it.
dism /online /enable-feature /featurename:LegacyComponents /all /norestart
dism /online /enable-feature /featurename:DirectPlay /all /norestart
rem Allow the game host port through the firewall (Windows-host tests).
netsh advfirewall firewall add rule name="dhnet 2300 tcp" dir=in action=allow protocol=TCP localport=2300
netsh advfirewall firewall add rule name="dhnet 2300 udp" dir=in action=allow protocol=UDP localport=2300
rem Show file extensions (easier to drive by hand).
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced" /v HideFileExt /t REG_DWORD /d 0 /f
rem The shared folder is written from the host: no SMB client caching, so new/changed files show at once.
for %%v in (DirectoryCacheLifetime FileNotFoundCacheLifetime FileInfoCacheLifetime) do reg add HKLM\SYSTEM\CurrentControlSet\Services\LanmanWorkstation\Parameters /v %%v /t REG_DWORD /d 0 /f
