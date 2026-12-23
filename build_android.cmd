@echo off
setlocal EnableExtensions EnableDelayedExpansion
chcp 65001 >nul

rem Сборка TRITON для Android (APK) через Gradle + NDK + CMake.
rem Использование:
rem   build_android.cmd            — собрать debug-APK (по умолчанию)
rem   build_android.cmd release    — собрать release-APK (без подписи)
rem   build_android.cmd install    — собрать debug-APK и поставить на подключённое устройство
rem   build_android.cmd clean      — удалить артефакты сборки
rem
rem При первом запуске скрипт сам скачает cmdline-tools и установит недостающие
rem пакеты SDK (платформа 35, NDK 28.2, CMake 3.22.1). Нужен интернет и JDK 17+.

set "ROOT=%~dp0"

if /i "%~1"=="clean" goto :clean
set "TASK=assembleDebug"
set "APK=app\build\outputs\apk\debug\app-debug.apk"
if /i "%~1"=="release" (
    set "TASK=assembleRelease" & set "APK=app\build\outputs\apk\release\app-release-unsigned.apk"
)
if /i "%~1"=="install" (
    set "TASK=installDebug" & set "APK=app\build\outputs\apk\debug\app-debug.apk"
)

rem --- Поиск JDK 17+: JAVA_HOME -> Android Studio JBR -> java в PATH ---
set "JAVA_CMD="
if defined JAVA_HOME if exist "%JAVA_HOME%\bin\java.exe" set "JAVA_CMD=%JAVA_HOME%\bin\java.exe"
if not defined JAVA_CMD if exist "%ProgramFiles%\Android\Android Studio\jbr\bin\java.exe" (
    set "JAVA_HOME=%ProgramFiles%\Android\Android Studio\jbr"
    set "JAVA_CMD=%JAVA_HOME%\bin\java.exe"
)
if not defined JAVA_CMD (
    for /f "delims=" %%J in ('where java 2^>nul') do if not defined JAVA_CMD set "JAVA_CMD=%%J"
)
if not defined JAVA_CMD (
    echo [ОШИБКА] JDK не найден. Установите JDK 17+ или откройте Android Studio хотя бы раз
    echo ^(тогда JBR появится в "%ProgramFiles%\Android\Android Studio\jbr"^),
    echo либо задайте переменную JAVA_HOME.
    exit /b 1
)

rem --- Поиск SDK: ANDROID_HOME -> ANDROID_SDK_ROOT -> путь по умолчанию ---
set "SDK="
if defined ANDROID_HOME if exist "%ANDROID_HOME%" set "SDK=%ANDROID_HOME%"
if not defined SDK if defined ANDROID_SDK_ROOT if exist "%ANDROID_SDK_ROOT%" set "SDK=%ANDROID_SDK_ROOT%"
if not defined SDK if exist "%LOCALAPPDATA%\Android\Sdk" set "SDK=%LOCALAPPDATA%\Android\Sdk"
if not defined SDK set "SDK=%LOCALAPPDATA%\Android\Sdk"

if not exist "%SDK%" mkdir "%SDK%"

rem --- cmdline-tools: скачать, если ещё нет ---
if not exist "%SDK%\cmdline-tools\latest\bin\sdkmanager.bat" (
    echo [Установка] Скачиваю cmdline-tools в %SDK% ...
    curl -L --fail -o "%TEMP%\triton-cmdline-tools.zip" "https://dl.google.com/android/repository/commandlinetools-win-11076708_latest.zip" || (echo [ОШИБКА] Не удалось скачать cmdline-tools & exit /b 1)
    powershell -NoProfile -Command "Expand-Archive -LiteralPath '%TEMP%\triton-cmdline-tools.zip' -DestinationPath '%SDK%\cmdline-tools-tmp' -Force" || (echo [ОШИБКА] Не удалось распаковать cmdline-tools & exit /b 1)
    move "%SDK%\cmdline-tools-tmp\cmdline-tools" "%SDK%\cmdline-tools\latest" >nul
    rd /s /q "%SDK%\cmdline-tools-tmp"
    del "%TEMP%\triton-cmdline-tools.zip"
)
set "SDKMANAGER=%SDK%\cmdline-tools\latest\bin\sdkmanager.bat"

rem --- Принять лицензии и доустановить недостающие пакеты ---
(for /L %%i in (1,1,60) do @echo y) > "%TEMP%\triton-yes.txt"
echo [Установка] Принимаю лицензии SDK ...
call "%SDKMANAGER%" --licenses --sdk_root="%SDK%" < "%TEMP%\triton-yes.txt" >nul 2>&1
set "MISSING="
if not exist "%SDK%\platforms\android-35" set "MISSING=%MISSING% platforms;android-35"
if not exist "%SDK%\build-tools\35.0.0" set "MISSING=%MISSING% build-tools;35.0.0"
if not exist "%SDK%\platform-tools" set "MISSING=%MISSING% platform-tools"
if not exist "%SDK%\ndk\28.2.13676358" set "MISSING=%MISSING% ndk;28.2.13676358"
if not exist "%SDK%\cmake\3.22.1" set "MISSING=%MISSING% cmake;3.22.1"
if defined MISSING (
    echo [Установка] Ставлю недостающие пакеты SDK:%MISSING% ...
    call "%SDKMANAGER%" --sdk_root="%SDK%"%MISSING% < "%TEMP%\triton-yes.txt"
)
del "%TEMP%\triton-yes.txt" 2>nul

rem --- local.properties для Gradle ---
if not exist "%ROOT%android\local.properties" (
    > "%ROOT%android\local.properties" echo sdk.dir=%SDK:\=/%
)

rem --- Сборка ---
echo.
echo [Сборка] gradlew %TASK% ...
pushd "%ROOT%android"
call gradlew.bat %TASK%
set "RC=%ERRORLEVEL%"
popd
if not "%RC%"=="0" (
    echo [ОШИБКА] Сборка завершилась с кодом %RC%.
    exit /b %RC%
)
echo.
echo [Готово] %ROOT%android\%APK%
exit /b 0

:clean
for %%D in ("android\.gradle" "android\build" "android\app\.gradle" "android\app\build" "android\app\.cxx") do (
    if exist "%ROOT%%%~D" rd /s /q "%ROOT%%%~D"
)
echo Каталоги сборки Android удалены.
exit /b 0
