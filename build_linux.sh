#!/usr/bin/env bash
# Сборка TRITON в Linux (включая WSL2) через CMake-пресеты.
# Использование:
#   ./build_linux.sh            — собрать Release (конфигурация по умолчанию)
#   ./build_linux.sh release    — собрать Release
#   ./build_linux.sh debug      — собрать Debug
#   ./build_linux.sh clean      — удалить каталог build-linux
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

usage() {
    cat <<'EOF'
Использование: ./build_linux.sh [release|debug|clean]
  release  собрать Release (по умолчанию)
  debug    собрать Debug
  clean    удалить каталог build-linux
EOF
}

CONFIG="${1:-release}"
case "$CONFIG" in
    release|Release) CONFIG=release ;;
    debug|Debug) CONFIG=debug ;;
    clean|Clean)
        rm -rf -- "$ROOT/build-linux"
        echo "Каталог build-linux удалён."
        exit 0
        ;;
    -h|--help|help)
        usage
        exit 0
        ;;
    *)
        echo "Неизвестный аргумент: $1" >&2
        usage >&2
        exit 2
        ;;
esac

if ! command -v cmake >/dev/null 2>&1; then
    echo "[ОШИБКА] CMake не найден." >&2
    echo "Установите CMake 3.24+ и инструменты сборки, например:" >&2
    echo "  sudo apt install build-essential cmake git" >&2
    exit 1
fi

PRESET="linux-$CONFIG"
BUILD_DIR="$ROOT/build-linux/$CONFIG"

# --- Конфигурация: пресет linux-release/linux-debug, при первом запуске скачивает SDL3 (нужен интернет) ---
echo "[Настройка] cmake --preset $PRESET ..."
cmake --preset "$PRESET"

# --- Сборка ---
JOBS="$(nproc 2>/dev/null || echo 2)"
echo "[Сборка] конфигурация $CONFIG (потоков: $JOBS) ..."
cmake --build --preset "$PRESET" --parallel "$JOBS"

echo
echo "[Готово] $BUILD_DIR/Triton"
