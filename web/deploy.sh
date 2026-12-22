#!/usr/bin/env bash
# Разворачивание браузерной версии «Тритона» на локальном Docker.
set -e
cd "$(dirname "$0")"

if ! command -v docker >/dev/null 2>&1; then
  echo "[!] Docker не найден. Установите Docker и запустите демон." >&2
  exit 1
fi

echo "[i] Сборка и запуск triton-web..."
docker compose up -d --build

echo
echo "[OK] Станция «Каллисто-II» в сети:  http://localhost:8080"
echo "     Логи:      docker compose logs -f"
echo "     Остановка: docker compose down   (данные остаются в томе triton-data)"
