@echo off
setlocal
title SignalDeck Uninstaller
set "TARGET=%LOCALAPPDATA%\Programs\SignalDeck"

echo.
echo  SignalDeck v1.3.0b - Uninstall
echo  ------------------------------
echo  Removing shortcuts and program files...
echo.

powershell -NoProfile -ExecutionPolicy Bypass -Command "$paths = @((Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\SignalDeck.lnk'), (Join-Path ([Environment]::GetFolderPath('Desktop')) 'SignalDeck.lnk')); foreach ($p in $paths) { if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Force -ErrorAction SilentlyContinue } }" >nul 2>&1
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /f >nul 2>&1

cd /d "%TEMP%"
if exist "%TARGET%" (
  echo  Scheduling removal of %TARGET%...
  start "" /b powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Sleep -Seconds 2; Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs\SignalDeck') -Recurse -Force -ErrorAction SilentlyContinue"
)

echo.
echo  SignalDeck has been uninstalled.
if /i not "%~1"=="/silent" pause
exit /b 0
