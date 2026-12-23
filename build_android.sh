#!/usr/bin/env bash
# Сборка TRITON для Android (APK) через Gradle + NDK + CMake.
# Использование:
#   ./build_android.sh            — собрать debug-APK (по умолчанию)
#   ./build_android.sh release    — собрать release-APK (без подписи)
#   ./build_android.sh install    — собрать debug-APK и поставить на подключённое устройство
#   ./build_android.sh clean      — удалить артефакты сборки
#
# При первом запуске скрипт сам скачает cmdline-tools и установит недостающие
# пакеты SDK (платформа 35, NDK 28.2, CMake 3.22.1). Нужен интернет и JDK 17+.
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

usage() {
    cat <<'EOF'
Использование: ./build_android.sh [debug|release|install|clean]
  debug    собрать debug-APK (по умолчанию)
  release  собрать release-APK (без подписи)
  install  собрать debug-APK и установить на подключённое устройство
  clean    удалить каталоги сборки Android
EOF
}

MODE="${1:-debug}"
case "$MODE" in
    debug|Debug) TASK="assembleDebug"; APK="app/build/outputs/apk/debug/app-debug.apk" ;;
    release|Release) TASK="assembleRelease"; APK="app/build/outputs/apk/release/app-release-unsigned.apk" ;;
    install|Install) TASK="installDebug"; APK="app/build/outputs/apk/debug/app-debug.apk" ;;
    clean|Clean)
        rm -rf -- "$ROOT/android/.gradle" "$ROOT/android/build" \
                  "$ROOT/android/app/.gradle" "$ROOT/android/app/build" "$ROOT/android/app/.cxx"
        echo "Каталоги сборки Android удалены."
        exit 0
        ;;
    -h|--help|help) usage; exit 0 ;;
    *) echo "Неизвестный аргумент: $MODE" >&2; usage >&2; exit 2 ;;
esac

# --- JDK 17+ -----------------------------------------------------------------
if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/java" ]; then
    if [ -x "/opt/android-studio/jbr/bin/java" ]; then
        export JAVA_HOME="/opt/android-studio/jbr"
    elif command -v java >/dev/null 2>&1; then
        export JAVA_HOME="$(dirname -- "$(dirname -- "$(command -v java)")")"
    else
        echo "[ОШИБКА] JDK не найден. Установите JDK 17+, например:" >&2
        echo "  sudo apt install openjdk-17-jdk   # или задайте JAVA_HOME" >&2
        exit 1
    fi
fi
JAVA_VER="$("$JAVA_HOME/bin/java" -version 2>&1 | head -1 | sed -E 's/.*"([0-9]+).*/\1/')"
if [ -n "$JAVA_VER" ] && [ "$JAVA_VER" -lt 17 ] 2>/dev/null; then
    echo "[ОШИБКА] Нужен JDK 17+, найден: $("$JAVA_HOME/bin/java" -version 2>&1 | head -1)" >&2
    exit 1
fi

# --- SDK ---------------------------------------------------------------------
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"
mkdir -p "$SDK"

# --- cmdline-tools: скачать, если ещё нет --------------------------------------
SDKMANAGER="$SDK/cmdline-tools/latest/bin/sdkmanager"
if [ ! -x "$SDKMANAGER" ]; then
    echo "[Установка] Скачиваю cmdline-tools в $SDK ..."
    URL="https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip"
    ZIP="$SDK/cmdline-tools.zip"
    curl -L --fail -o "$ZIP" "$URL"
    mkdir -p "$SDK/cmdline-tools-tmp"
    if command -v unzip >/dev/null 2>&1; then
        unzip -q "$ZIP" -d "$SDK/cmdline-tools-tmp"
    else
        # Без unzip распаковываем штатным jar из JDK.
        ( cd "$SDK/cmdline-tools-tmp" && "$JAVA_HOME/bin/jar" -xf "$ZIP" )
    fi
    mv "$SDK/cmdline-tools-tmp/cmdline-tools" "$SDK/cmdline-tools/latest"
    rmdir "$SDK/cmdline-tools-tmp"
    rm -f "$ZIP"
fi

# --- Принять лицензии и доустановить недостающие пакеты -------------------------
echo "[Установка] Принимаю лицензии SDK ..."
yes | "$SDKMANAGER" --licenses --sdk_root="$SDK" >/dev/null

MISSING=()
[ -d "$SDK/platforms/android-35" ] || MISSING+=("platforms;android-35")
[ -d "$SDK/build-tools/35.0.0" ] || MISSING+=("build-tools;35.0.0")
[ -d "$SDK/platform-tools" ] || MISSING+=("platform-tools")
[ -d "$SDK/ndk/28.2.13676358" ] || MISSING+=("ndk;28.2.13676358")
[ -d "$SDK/cmake/3.22.1" ] || MISSING+=("cmake;3.22.1")
if [ "${#MISSING[@]}" -gt 0 ]; then
    echo "[Установка] Ставлю недостающие пакеты SDK: ${MISSING[*]} ..."
    yes | "$SDKMANAGER" --sdk_root="$SDK" "${MISSING[@]}"
fi

# --- local.properties для Gradle ------------------------------------------------
if [ ! -f "$ROOT/android/local.properties" ]; then
    printf 'sdk.dir=%s\n' "$SDK" > "$ROOT/android/local.properties"
fi

# --- Сборка ---------------------------------------------------------------------
echo
echo "[Сборка] gradlew $TASK ..."
chmod +x "$ROOT/android/gradlew"
( cd "$ROOT/android" && JAVA_HOME="$JAVA_HOME" ./gradlew "$TASK" )

echo
echo "[Готово] $ROOT/android/$APK"
