@echo off
REM ============================================================================
REM CleanFeed — Windows Installer Script (VST3)
REM Устанавливает CleanFeed.vst3 в системную папку VST3.
REM Запускать после сборки в Visual Studio.
REM ============================================================================
setlocal enabledelayedexpansion

echo ========================================
echo     CleanFeed — Windows Installer
echo ========================================
echo.

REM --- Определяем пути -------------------------------------------------------
set "SCRIPT_DIR=%~dp0"
set "PROJECT_DIR=%SCRIPT_DIR%.."
set "BUILD_DIR=%PROJECT_DIR%\Build"
set "VST3_SRC=%BUILD_DIR%\CleanFeed_artefacts\Release\VST3\CleanFeed.vst3"
set "VST3_DEST=%ProgramFiles%\Common Files\VST3\CleanFeed.vst3"

REM --- Проверка прав администратора -----------------------------------------
net session >nul 2>&1
if %errorLevel% neq 0 (
    echo [WARN] Запустите скрипт от имени администратора:
    echo  右键-click на install-windows.bat → "Запуск от имени администратора"
    echo   Или в терминале:
    echo     powershell -Command "Start-Process '%~0' -Verb RunAs"
    echo.
    echo Пытаюсь повысить привилегии...
    powershell -Command "Start-Process cmd -ArgumentList '/c %~0' -Verb RunAs"
    exit /b 1
)

REM --- Проверка наличия сборки ---------------------------------------------
if not exist "%VST3_SRC%" (
    echo [ERROR] Сборка не найдена: %VST3_SRC%
    echo.
    echo Сначала соберите плагин в Visual Studio:
    echo   1. Откройте Build/CleanFeed.vcxproj
    echo   2. Выберите Release
    echo   3. Соберите проект CleanFeed
    echo.
    echo Или через командную строку:
    echo   cmake --build %BUILD_DIR% --config Release --target CleanFeed
    echo.
    pause
    exit /b 1
)

REM --- Установка VST3 -------------------------------------------------------
echo [1/3] Удаляем старую версию...
if exist "%VST3_DEST%" (
    rmdir /s /q "%VST3_DEST%"
    echo   - Старая версия удалена
)

echo [2/3] Копируем CleanFeed.vst3...
xcopy "%VST3_SRC%" "%VST3_DEST%" /E /I /Q >nul
if %errorLevel% equ 0 (
    echo   - Успешно скопировано
) else (
    echo [ERROR] Ошибка при копировании!
    pause
    exit /b 1
)

REM --- Проверка -------------------------------------------------------------
echo [3/3] Проверка установки...
if exist "%VST3_DEST%\Contents\Win64\CleanFeed.vst3" (
    echo.
    echo ========================================
    echo  Установка завершена успешно!
    echo ========================================
    echo.
    echo   Плагин установлен в:
    echo     %VST3_DEST%
    echo.
    echo   Перезапустите вашу DAW (Live, Cubase, Reaper, FL Studio...)
    echo   Плагин появится в списке FX ^| Restoration ^| CleanFeed
    echo.
) else if exist "%VST3_DEST%\CleanFeed.vst3" (
    echo.
    echo ========================================
    echo  Установка завершена с предупреждением!
    echo ========================================
    echo.
    echo   Файл скопирован, но проверка
    echo   структуры не пройдена.
    echo.
) else (
    echo [WARN] Проверка не пройдена.
    echo   Проверьте вручную: %VST3_DEST%
)

pause