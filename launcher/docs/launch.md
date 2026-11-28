# Запуск через Game Adapter SDK

Лаунчер читает каталог `https://s3.orvex.download/games/catalog.json`. В репозитории `catalog.json` содержит пустой массив. Запись опубликованного адаптера содержит уникальное имя `name` и относительный путь DLL `adapter` под `/games/`. Каталог и DLL загружаются по HTTPS и ограничены 256 КиБ и 128 МиБ соответственно. Записи с прежним `"launch": "inject"` тоже поддерживаются.

## Публикация SDK

`make client` на Windows собирает обе архитектуры и складывает файлы публикации в `release/games/`. Разместите их рядом с `catalog.json`:

| EXE игры | Клиентская библиотека | Нативный рантайм |
| --- | --- | --- |
| x64 | `mp_client_x64.dll` | `mp_game_x64.dll` |
| x86 | `mp_client_x86.dll` | `mp_game_x86.dll` |

Собирайте адаптер с импортными библиотеками SDK той же архитектуры и выпускайте его вместе с совместимой версией SDK. Для поставляемых Release DLL собирайте адаптер совместимым MSVC с `/MD` и `_ITERATOR_DEBUG_LEVEL=0`. На компьютере игрока нужен Visual C++ Redistributable соответствующей разрядности. Каталог адаптера сохраняет поля `name` и `adapter`.

## Запуск игры

Лаунчер сохраняет EXE, ник, IPv4-адрес и порт в `%APPDATA%\universal_mp\launcher.json`. По разрядности выбранного EXE лаунчер скачивает адаптер и соответствующие DLL SDK во временный каталог. Загружает в созданный процесс сначала рантайм под импортным именем `mp_game.dll`, затем клиентскую DLL и адаптер. Игра получает `ORVEX_MP_ADDRESS`, `ORVEX_MP_PORT` и `ORVEX_MP_NICKNAME` в своём окружении. Параметры читаются адаптером через `mp::read_adapter_connection` из `mp/adapter/windows_launch.hpp`.

«Игра запущена» означает, что SDK и DLL адаптера загружены. Адаптер сам инициализируется, ждёт готовности игрового мира и обслуживает сетевую сессию. Закрытие окна лаунчера отменяет незаконченные запуски. Уже запущенные игры продолжают работать. Фоновый процесс лаунчера освобождает временные файлы при выходе игры.

Параметр «Разрешить запуск второй игры» позволяет запустить ещё один EXE после загрузки первой DLL. Выбранные адрес, порт и ник сохраняются отдельно в окружении каждого процесса.

Самостоятельный SDK Sandbox запускается напрямую для разработки и тестов. Его синтаксис — `mp_adapter_sandbox.exe <absolute-adapter-path> <server-address> <port> <nickname>`.

## Проверка Windows

Из корня репозитория в Developer PowerShell с MSVC 2022, Python и настроенным `VCPKG_ROOT`:

```powershell
cmake --preset windows -DBUILD_TESTING=ON
cmake --build --preset windows --parallel
ctest --preset windows --output-on-failure
make launcher
python tests/launcher_smoke.py release/launcher.exe build/windows
```

Для приёмки SDK x86 с тем же лаунчером и Sandbox-сервером x64:

```powershell
cmake --preset windows-x86 -DBUILD_TESTING=ON
cmake --build --preset windows-x86 --parallel
ctest --preset windows-x86 --output-on-failure
python tests/launcher_smoke.py release/launcher.exe build/windows-x86 --server-build build/windows
```

Сценарий проверяет загрузку SDK и адаптера, импортирующего клиентскую DLL, в тестовый EXE при недоступном сервере. Он также проверяет изоляцию окружения двух процессов, отсутствие или ошибку загрузки SDK, отмену и удаление временных файлов. Самостоятельные клиенты Sandbox отдельно проверяют движение, анимацию и серверную коррекцию в режимах `state` и `input`.
