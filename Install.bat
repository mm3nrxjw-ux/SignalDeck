@echo off
setlocal
title SignalDeck Installer
set "TARGET=%LOCALAPPDATA%\Programs\SignalDeck"
set "SRC=%~dp0"

echo.
echo  SignalDeck v1.3.0b - Digital Modes Suite (Demo Beta)
echo  ----------------------------------------
echo  Installing to: %TARGET%
echo.

if not exist "%TARGET%" mkdir "%TARGET%"
if errorlevel 1 (
  echo  ERROR: Could not create the install folder.
  if /i not "%~1"=="/silent" pause
  exit /b 1
)

copy /Y "%SRC%SignalDeck.exe" "%TARGET%\SignalDeck.exe" >nul
if errorlevel 1 (
  echo  ERROR: Could not copy SignalDeck.exe. Is SignalDeck still running?
  if /i not "%~1"=="/silent" pause
  exit /b 1
)
if exist "%SRC%samples" (
  if not exist "%TARGET%\samples" mkdir "%TARGET%\samples"
  copy /Y "%SRC%samples\*" "%TARGET%\samples\" >nul
)
if exist "%SRC%screenshots" (
  if not exist "%TARGET%\screenshots" mkdir "%TARGET%\screenshots"
  copy /Y "%SRC%screenshots\*" "%TARGET%\screenshots\" >nul
)
if exist "%SRC%licenses" (
  if not exist "%TARGET%\licenses" mkdir "%TARGET%\licenses"
  copy /Y "%SRC%licenses\*" "%TARGET%\licenses\" >nul
)
for %%F in (README.md LICENSE THIRD_PARTY_NOTICES.md Uninstall.bat) do (
  if exist "%SRC%%%F" copy /Y "%SRC%%%F" "%TARGET%\%%F" >nul
)

echo  Creating shortcuts...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ws = New-Object -ComObject WScript.Shell; $target = Join-Path $env:LOCALAPPDATA 'Programs\SignalDeck\SignalDeck.exe'; $work = Join-Path $env:LOCALAPPDATA 'Programs\SignalDeck'; $start = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\SignalDeck.lnk'; $s = $ws.CreateShortcut($start); $s.TargetPath = $target; $s.WorkingDirectory = $work; $s.Description = 'SignalDeck Digital Modes Suite'; $s.Save(); $desk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'SignalDeck.lnk'; $d = $ws.CreateShortcut($desk); $d.TargetPath = $target; $d.WorkingDirectory = $work; $d.Description = 'SignalDeck Digital Modes Suite'; $d.Save()" >nul 2>&1

echo  Registering uninstall entry...
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v DisplayName /t REG_SZ /d "SignalDeck Digital Modes Suite" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v DisplayVersion /t REG_SZ /d "1.3.0b" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v Publisher /t REG_SZ /d "SignalDeck" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v InstallLocation /t REG_SZ /d "%TARGET%" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v DisplayIcon /t REG_SZ /d "%TARGET%\SignalDeck.exe" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v UninstallString /t REG_SZ /d "\"%TARGET%\Uninstall.bat\"" /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v NoModify /t REG_DWORD /d 1 /f >nul 2>&1
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SignalDeck" /v NoRepair /t REG_DWORD /d 1 /f >nul 2>&1

echo.
echo  Installed successfully.
if /i not "%~2"=="/nolaunch" (
  echo  Starting SignalDeck...
  start "" "%TARGET%\SignalDeck.exe"
) else (
  echo  Skipping launch - /nolaunch.
)
if /i not "%~1"=="/silent" (
  echo  SignalDeck is starting. Keep the launcher window open while using the app.
  pause
)
exit /b 0
