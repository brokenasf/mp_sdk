# mp_game

Основа для мультиплеерного проекта. Windows DLL включает нативные хуки с групповым управлением, обратимые патчи и поиск сигнатур, файловые логи и отчёты об исключениях, ImGui Win32/DX11 и сетевые колбэки.

- [Подключение DLL, хуков, оверлея и сетевых сессий](docs/windows-integration.md)
- [Контракт Game Adapter SDK](docs/game-adapter-sdk.md)
- [Правила разработки](RULES.md)
- [Правила игровых адаптеров](game_mp_rules.md)
- [Дорожная карта SDK](docs/ROADMAP.md)
- [C++ SDK игрового мира и Sandbox](docs/world-sdk.md)
- [Lua SDK, расширения сервера и ресурсы](docs/scripting-sdk.md)
- [Проверочный EXE](sdk/examples/windows_smoke.cpp)
- [Отдельная сборка лаунчера](launcher/docs/build.md)

`core/` содержит общий протокол, транспорт и исходники DLL. `client/` и `server/` содержат реализации сетевых сессий, а `server/` также включает выделенный сервер. Публичные заголовки и примеры находятся в `sdk/`. `vendor` содержит версии MinHook и Dear ImGui из исходного проекта.

## Сборка и тесты через Make

Укажите путь к vcpkg в `VCPKG_ROOT`. Нужны GNU Make и CMake, а на macOS и Linux также Ninja. На Windows запускайте GNU Make из оболочки с доступом к инструментам Visual Studio.

```sh
make client
make server
make test
```

На Windows также доступны:

```powershell
make launcher
```

На Windows один `make client` собирает обе архитектуры. В `release/games/` появятся `mp_client_x64.dll`, `mp_client_x86.dll`, `mp_game_x64.dll` и `mp_game_x86.dll`. Публикуйте эти файлы в `games/` рядом с `catalog.json`. Лаунчер скачивает только комплект выбранного EXE. [Формат поставки](launcher/docs/launch.md)

Windows x64-клиент, сервер и лаунчер выходят в корневой `release/` как `mp_headless.exe`, `server_dedicated.exe` и `launcher.exe`. Клиент x86 и его локальные DLL находятся в `release/x86/`. Каталог репозитория пуст. Sandbox остаётся примером SDK и собирается вместе с тестами. Адаптеры, зарегистрированные в сборке, используют `make build-adapter <game>`.

Make выбирает пресет клиента и сервера по текущей ОС. Промежуточные файлы CMake остаются в `build/macos`, `build/linux`, `build/windows` или `build/windows-x86`. Локальные аргументы конфигурации можно передать через `CMAKE_ARGS`.

## Сборка Windows x64

Нужны Visual Studio 2022 Build Tools, Windows SDK и CMake. Укажите установленный vcpkg в `VCPKG_ROOT`.

```powershell
cmake --preset windows
cmake --build --preset windows --parallel
ctest --preset windows
cmake --install build/windows --config Release --prefix install
```

В `install/` будут `bin/mp_client_x64.dll`, `bin/mp_game.dll`, их импортные библиотеки в `lib/` и заголовки в `include/`. Пакет CMake подключается через `find_package(mp_sdk CONFIG REQUIRED)`. Манифест vcpkg сохраняет baseline исходного проекта. nlohmann-json входит в основные зависимости SDK.
