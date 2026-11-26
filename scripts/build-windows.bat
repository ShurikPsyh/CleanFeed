@echo off
REM ============================================================================
REM CleanFeed - Windows VST3 build
REM   Usage:  build-windows.bat C:\path\to\JUCE
REM   Needs:  Visual Studio 2022 (Desktop C++), CMake 3.22+
REM ============================================================================
setlocal enabledelayedexpansion
set "SCRIPT_DIR=%~dp0"
set "PROJECT_DIR=%SCRIPT_DIR%.."

if "%~1"=="" (
    echo Usage: build-windows.bat C:\path\to\JUCE
    exit /b 1
)
set "JUCE_PATH=%~1"
if not exist "%JUCE_PATH%\CMakeLists.txt" (
    echo [ERROR] JUCE not found at "%JUCE_PATH%"
    exit /b 1
)

echo === CleanFeed Windows build ===
cmake -S "%PROJECT_DIR%" -B "%PROJECT_DIR%\Build" -G "Visual Studio 17 2022" -A x64 ^
      -DJUCE_PATH="%JUCE_PATH%"
if errorlevel 1 exit /b 1

cmake --build "%PROJECT_DIR%\Build" --config Release --target CleanFeed_VST3
if errorlevel 1 exit /b 1

set "OUT=%PROJECT_DIR%\Build\CleanFeed_artefacts\Release\VST3\CleanFeed.vst3"
echo.
if exist "%OUT%" (
    echo Built: %OUT%
    echo Install with: scripts\install-windows.bat
) else (
    echo [WARN] artefact not found, check the Build folder
)
