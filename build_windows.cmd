@echo off
setlocal EnableExtensions
chcp 65001 >nul

rem Пресеты и каталог build считаются от корня репозитория, поэтому не
rem зависим от того, из какого каталога запущен скрипт.
cd /d "%~dp0"
if errorlevel 1 (
    echo [ОШИБКА] Не удалось перейти в каталог скрипта: %~dp0
    exit /b 1
)

rem Сборка TRITON в Visual Studio 2026 через CMake-пресеты.
rem Использование:
rem   build_windows.cmd            — собрать Release (конфигурация по умолчанию)
rem   build_windows.cmd release    — собрать Release
rem   build_windows.cmd debug      — собрать Debug
rem   build_windows.cmd clean      — удалить каталог build

set "CONFIG=release"
set "CFGDIR=Release"
if /i "%~1"=="release" set "CONFIG=release"
if /i "%~1"=="debug" (set "CONFIG=debug" & set "CFGDIR=Debug")
if /i "%~1"=="clean" goto clean

rem --- Поиск CMake: PATH -> поставка VS2026 (vswhere) -> стандартный путь ---
set "CMAKE="
where cmake >nul 2>nul && set "CMAKE=cmake"

if not defined CMAKE call :find_vs_cmake

if not defined CMAKE if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "CMAKE=%ProgramFiles%\CMake\bin\cmake.exe"

if not defined CMAKE (
    echo [ОШИБКА] CMake не найден.
    echo Установите Visual Studio 2026 с нагрузкой "Разработка классических приложений на C++"
    echo или добавьте CMake в PATH.
    exit /b 1
)

rem --- Конфигурация: пресет vs2026, при первом запуске скачивает SDL3 (нужен интернет) ---
if not exist "%~dp0build\CMakeCache.txt" (
    echo [Настройка] cmake --preset vs2026 ...
    "%CMAKE%" --preset vs2026
    if errorlevel 1 exit /b 1
)

rem --- Сборка ---
echo [Сборка] конфигурация %CONFIG% ...
"%CMAKE%" --build --preset %CONFIG%
if errorlevel 1 exit /b 1

echo.
echo [Готово] %~dp0build\%CFGDIR%\Triton.exe
exit /b 0

:clean
if exist "%~dp0build" rmdir /s /q "%~dp0build"
echo Каталог build удалён.
exit /b 0

:find_vs_cmake
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 0
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -version 18.0 -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    if exist "%%I\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE=%%I\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
)
exit /b 0
