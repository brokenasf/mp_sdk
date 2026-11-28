# mp_game

Основа для мультиплеерного проекта. Windows DLL включает нативные хуки с групповым управлением и поиском сигнатур, файловые логи и отчёты об исключениях, ImGui Win32/DX11 и сетевые колбэки.

- [Подключение DLL, хуков, оверлея и сетевых сессий](docs/windows-integration.md)
- [Правила разработки](RULES.md)
- [Дорожная карта SDK](docs/ROADMAP.md)
- [C++ SDK игрового мира и Sandbox](docs/world-sdk.md)
- [Проверочный EXE](sdk/examples/windows_smoke.cpp)
- [Отдельная сборка лаунчера](launcher/docs/build.md)

`core/` содержит общий протокол, транспорт и исходники DLL. `client/` и `server/` содержат реализации сетевых сессий, а `server/` также включает выделенный сервер. Публичные заголовки и примеры находятся в `sdk/`. `vendor` содержит версии MinHook и Dear ImGui из исходного проекта. В `launcher/compat/samp/` лежат параметры прежнего запуска и готовая DLL SA-MP. Игровые detour, структуры памяти, пакеты и сигнатуры конкретной GTA остаются в исходном адаптере `samp_de`.

## Сборка и тесты через Make

Укажите путь к vcpkg в `VCPKG_ROOT`. Нужны GNU Make и CMake, а на macOS и Linux также Ninja. На Windows запускайте GNU Make из оболочки с доступом к инструментам Visual Studio.

```sh
make client
make server
make test
```

Make выбирает пресет по текущей ОС. Сборка идёт в `build/macos`, `build/linux` или `build/windows`. Локальные аргументы конфигурации можно передать через `CMAKE_ARGS`.

## Сборка Windows x64

Нужны Visual Studio 2022 Build Tools, Windows SDK и CMake. Укажите установленный vcpkg в `VCPKG_ROOT`.

```powershell
cmake --preset windows
cmake --build --preset windows --parallel
ctest --preset windows
cmake --install build/windows --config Release --prefix install
```

В `install/` будут `bin/mp_game.dll`, `lib/mp_game.lib` и заголовки в `include/`. Пакет CMake подключается через `find_package(mp_sdk CONFIG REQUIRED)`. Манифест vcpkg сохраняет baseline исходного проекта. Для адаптера с nlohmann-json задайте `-DVCPKG_MANIFEST_FEATURES=json` при конфигурации.