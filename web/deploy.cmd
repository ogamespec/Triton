@echo off
rem Разворачивание браузерной версии «Тритона» на локальном Docker.
rem Использование: deploy.cmd  (из папки web) — соберёт образ и поднимет контейнер.
setlocal
cd /d "%~dp0"

where docker >nul 2>nul
if errorlevel 1 (
  echo [!] Docker не найден. Установите Docker Desktop и запустите его.
  exit /b 1
)

echo [i] Сборка и запуск triton-web...
docker compose up -d --build
if errorlevel 1 (
  echo [!] Ошибка запуска. Смотрите вывод выше.
  exit /b 1
)

echo.
echo [OK] Станция «Каллисто-II» в сети:  http://localhost:8080
echo     Логи:      docker compose logs -f
echo     Остановка: docker compose down   (данные остаются в томе triton-data)
endlocal
