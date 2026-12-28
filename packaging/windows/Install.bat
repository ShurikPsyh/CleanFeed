@echo off
setlocal
rem CleanFeed 4.0 — manual Windows VST3 install (run as Administrator).
net session >nul 2>&1
if errorlevel 1 (
  echo Please right-click this file and choose "Run as administrator".
  pause
  exit /b 1
)
set "SRC=%~dp0CleanFeed.vst3"
set "DST=%ProgramFiles%\Common Files\VST3\CleanFeed.vst3"
if not exist "%SRC%" (
  echo CleanFeed.vst3 folder not found next to this script.
  pause
  exit /b 1
)
if not exist "%ProgramFiles%\Common Files\VST3" mkdir "%ProgramFiles%\Common Files\VST3"
xcopy "%SRC%" "%DST%\" /E /I /Y >nul
if errorlevel 1 (
  echo Copy failed.
  pause
  exit /b 1
)
echo CleanFeed installed to "%DST%".
echo Restart your DAW (FX -^> Restoration -^> CleanFeed).
pause
