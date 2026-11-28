# Запуск через Game Adapter SDK

Каталог `https://s3.orvex.download/games/catalogs.json` содержит список игр. У каждой записи два поля.

```json
[
  {"name": "Sandbox", "adapter": "sandbox/mp_sandbox_adapter.dll"}
]
```

`name` уникален в каталоге. `adapter` — относительный путь DLL под `/games/`. Каталог и DLL загружаются по HTTPS с этого источника. Формат v1 использует HTTPS без подписи или хеша. Каталог и адаптер ограничены 256 КиБ и 128 МиБ соответственно.

## Контракт EXE

Лаунчер сохраняет выбранные EXE, ник, IPv4-адрес и порт в `%APPDATA%\orvex-rp\launcher.json`. При запуске скачивает DLL во временный каталог и вызывает:

```text
<exe> <absolute-adapter-path> <server-address> <port> <nickname> --ready-event <name>
```

В точке входа EXE используйте `mp::parse_adapter_launch` из `mp/adapter/windows_launch.hpp`. EXE загружает DLL через `mp::AdapterClient` в собственном процессе. После входа в сессию выставляет указанное событие Windows. До готовности код выхода 3 означает отказ загрузки адаптера, 4 — отказ подключения. Остальные коды до готовности означают ранний выход. Лаунчер ждёт готовность до 15 секунд. После запуска он ждёт завершения своего дочернего процесса и освобождает временный файл. Закрытие интерфейса отменяет незавершённую загрузку после возврата текущей операции WinHTTP. Если игра уже сообщила о готовности, она продолжает работать, а фоновый процесс лаунчера ждёт её завершения для уборки. Исходники прежнего инжектора компилируются в проекте лаунчера. Для сборок, запускаемых по этому контракту, загрузка адаптера выполняется из штатной точки входа игры.

## Проверка Windows

Из корня репозитория в Developer PowerShell с MSVC 2022, Python и настроенным `VCPKG_ROOT`:

```powershell
cmake --preset windows -DBUILD_TESTING=ON
cmake --build --preset windows --parallel
ctest --preset windows --output-on-failure
msbuild launcher/launcher.vcxproj /p:Configuration=Release /p:Platform=x64
python tests/launcher_smoke.py x64/Release/launcher.exe build/windows
```

Сценарий использует локальный каталог и Sandbox. Два клиента проверяют движение и анимацию, а в режиме `input` — серверную коррекцию. Он проверяет успех в режимах `state` и `input`, неверный путь в каталоге, отсутствующую DLL, несовместимый ABI выход EXE до сигнала готовности и очистку при отмене загрузки. `runtime_sdk_smoke` проверяет сигнатуры, хуки и применение и снятие группы патчей без графики. `sdk_patch_rollback` проверяет откат при сбое после первой записи. `runtime_smoke` дополнительно проверяет DX11.
