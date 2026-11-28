# mp_game

Основа для мультиплеерного проекта. Windows DLL включает нативные хуки с групповым управлением и поиском сигнатур, файловые логи и отчёты об исключениях, ImGui Win32/DX11 и сетевые колбэки.

- [Подключение DLL, хуков, оверлея и сетевых сессий](docs/windows-integration.md)
- [Правила разработки](RULES.md)
- [Проверочный EXE](examples/windows_smoke.cpp)
- [Отдельная сборка лаунчера](launcher/docs/build.md)

`core` содержит исходники DLL. `vendor` содержит версии MinHook и Dear ImGui из исходного проекта. В `launcher/compat/samp/` лежат параметры прежнего запуска и готовая DLL SA-MP. Игровые detour, структуры памяти, пакеты и сигнатуры конкретной GTA остаются в исходном адаптере `samp_de`.

## Сборка Windows x64

Нужны Visual Studio 2022 Build Tools, Windows SDK и CMake. Укажите установленный vcpkg в `VCPKG_ROOT`.

```powershell
cmake --preset windows
cmake --build --preset windows --parallel
ctest --preset windows
cmake --install build/windows --config Release --prefix sdk
```

В `sdk/` будут `bin/mp_game.dll`, `lib/mp_game.lib` и заголовки в `include/`. Манифест vcpkg сохраняет baseline исходного проекта. Для адаптера с nlohmann-json задайте `-DVCPKG_MANIFEST_FEATURES=json` при конфигурации.