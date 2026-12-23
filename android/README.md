# TRITON — сборка под Android (APK)

Каталог `android/` содержит систему сборки Android-версии игры: Gradle-проект, который собирает
тот же код на C++20 + SDL3, что и десктопные версии, и упаковывает его в обычный APK.

Никаких отдельных исходников для Android нет — собирается один и тот же `src/`, только цель
на Android собирается как разделяемая библиотека `libmain.so` (её загружает `SDLActivity`
после `libSDL3.so`), а игровые ресурсы из корневого `assets/` упаковываются в APK как есть.

## Что понадобится

- **JDK 17+** (OpenJDK 17/21, подходит и JBR из Android Studio);
- **Git** (нужен при первой настройке: SDL 3.4.22 скачивается через FetchContent);
- доступ в Интернет при первой сборке.

Всё остальное (SDK-платформа 35, build-tools, platform-tools, NDK 28.2.13676358, CMake 3.22.1,
сам Gradle 8.12) скрипты сборки скачают и установят автоматически — около 3–4 ГБ в каталог SDK.

Каталог SDK выбирается так: переменная `ANDROID_HOME` / `ANDROID_SDK_ROOT`, затем стандартный
путь (`%LOCALAPPDATA%\Android\Sdk` на Windows, `~/Android/Sdk` на Linux). Там же создаётся
структура `cmdline-tools/latest`, как у обычной установки Android Studio.

## Быстрая сборка

Windows (из корня репозитория):

```bat
build_android.cmd            :: debug-APK (по умолчанию)
build_android.cmd release    :: release-APK (без подписи)
build_android.cmd install    :: поставить debug-APK на подключённое устройство (adb)
build_android.cmd clean      :: удалить артефакты сборки
```

Linux / WSL2 / macOS:

```bash
./build_android.sh           # debug-APK (по умолчанию)
./build_android.sh release   # release-APK (без подписи)
./build_android.sh install   # установить на подключённое устройство
./build_android.sh clean     # удалить артефакты сборки
```

Результат: `android/app/build/outputs/apk/debug/app-debug.apk` (debug-версия подписана
отладочным ключом и сразу устанавливается на устройство). Первый запуск занимает
15–30 минут: скачиваются SDK-пакеты, Gradle, зависимости и SDL3; дальше сборка инкрементальная.

Приложение ставится как **«TRITON»** (`org.ogamespec.triton`), игра всегда в горизонтальной
ориентации. Сохранения и карта Бездны лежат во внутренней памяти приложения
(`SDL_GetPrefPath("Triton", "Triton")`).

## Как это устроено

```
android/
  build.gradle              корневой Gradle-файл (AGP 8.9.1)
  settings.gradle           подключение модуля :app
  gradle.properties         настройки JVM для Gradle
  gradle/wrapper/           gradle-wrapper (Gradle 8.12 скачивается сам)
  gradlew, gradlew.bat      лаунчеры Gradle
  app/
    build.gradle            модуль приложения (см. ниже)
    proguard-rules.pro      сохранение JNI-методов SDL при minify
    src/main/
      AndroidManifest.xml   активити SDLActivity, горизонтальная ориентация
      java/org/libsdl/app/  Java-часть SDL (скопирована из SDL release-3.4.22)
      res/                  иконки из assets/icon.png, строки, тема (fullscreen)
```

Сборка идёт в три ступени:

1. **Gradle** запускает `externalNativeBuild` с CMake и NDK-тулчейном;
2. **CMake** — это общий корневой `CMakeLists.txt`: под `ANDROID` он скачивает SDL3
   (FetchContent) и собирает игру как `libmain.so`, SDL собирается как `libSDL3.so`;
3. **Gradle** упаковывает в APK обе библиотеки и игровые ресурсы — берутся прямо из
   корневого каталога `assets/` (`assets.srcDir '../../assets'` в `app/build.gradle`),
   поэтому правки ресурсов не нужно дублировать.

При запуске Java-часть SDL (`org.libsdl.app.SDLActivity`) загружает `libSDL3.so` и `libmain.so`,
вызывает `SDL_RunApp` — и дальше работают стандартные SDL-колбэки из `src/main.cpp`.

## Настройка под себя

- **ABI**: по умолчанию собирается только `arm64-v8a` (все современные устройства).
  Для эмулятора добавьте `'x86_64'`, для старых устройств — `'armeabi-v7a'`
  (раскомментируйте строку `abiFilters` в `android/app/build.gradle`). Каждый ABI
  увеличивает APK и время сборки.
- **Версия/идентификатор**: `applicationId`, `versionCode`, `versionName` — в
  `android/app/build.gradle`.
- **Подпись release**: собранная `app-release-unsigned.apk` без подписи. Самый простой способ
  — добавить `signingConfig` в `android/app/build.gradle`:

  ```groovy
  android {
      signingConfigs {
          release {
              storeFile file('my-release.keystore')
              storePassword '...'
              keyAlias '...'
              keyPassword '...'
          }
      }
      buildTypes.release.signingConfig = signingConfigs.release
  }
  ```

  Ключ создаётся один раз: `%JAVA_HOME%\bin\keytool -genkeypair -v -keystore my-release.keystore -alias triton -keyalg RSA -keysize 2048 -validity 10000`.
- **Android Studio**: каталог `android/` открывается как готовый проект
  («Open» → выбрать `android/`); IDE переопределит `local.properties` сама.

## Детали и подводные камни

- **Ресурсы читаются через SDL_IOStream** (`SDL_LoadFile`, `SDL_LoadBMP`): на Android файлы
  внутри APK недоступны через `stdio`, их отдаёт asset manager. В `src/app.cpp` для Android
  `assetDir_` пуст — пути вида `fonts/Play-Regular.ttf` разрешаются через APK-активы.
- **Игра вписывается в безопасную область экрана** (`SDL_GetWindowSafeArea`): статус-бар
  и жестовая панель (edge-to-edge на Android 15+) не перекрывают интерфейс. Событие
  `SDL_EVENT_WINDOW_SAFE_AREA_CHANGED` пересчитывает разметку.
- **Управление без клавиатуры**: тап по карте — шаг (тап во врага — атака в ближнем бою,
  тап по дальней клетке — один шаг в её сторону); в нижней панели вместо подсказок клавиатуры
  рисуется панель действий (`drawTouchBar` в `src/screens.cpp`): гарпун/сонар/разряд/умение/
  ультиматив/вдох/ожидание, модули с запасом, карта, пауза, турели в «Защите Ядра». Кнопка
  «Назад» работает как `Esc`. На десктопе панель включается командой консоли `touchui on`.
- **Java-файлы** в `app/src/main/java/org/libsdl/app/` скопированы из SDL
  release-3.4.22 (лицензия zlib). При обновлении SDL их нужно обновить из того же тега.
- **Несколько SDL-подсказок** при необходимости задаются через `<meta-data android:name="SDL_ENV.…">`
  в `AndroidManifest.xml`.
- **Gradle-кэш** (~1 ГБ) лежит в `~/.gradle`, сборочные артефакты — в `android/app/build/`
  и `android/app/.cxx/` (удаляются `build_android.cmd clean`).
