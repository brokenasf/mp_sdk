# Game Adapter SDK

Приложение создаёт `mp::AdapterClient` на игровом потоке и передаёт ему абсолютный путь к локальной DLL или SO. Модуль реализует публичный заголовок `mp/adapter/adapter.h` и экспортирует `mp_adapter_query` с C linkage и `MP_CALL`. Хост запрашивает ABI v1. Таблица и строки метаданных принадлежат модулю и действуют до выгрузки. Размер таблицы задаётся через `sizeof(mp_adapter_v1)`. ID игры, версия, поддерживаемые сборки и флаг `MP_ADAPTER_STATE` обязательны. Для `MP_ADAPTER_INPUT` требуются все три функции этого режима.

## Внешняя сборка

Установите пакет командой `cmake --install build/windows --config Release --prefix install`, подставив своё дерево сборки. `CMAKE_PREFIX_PATH` внешнего проекта указывает на установленный пакет.

```cmake
find_package(mp_sdk CONFIG REQUIRED)

add_library(my_adapter MODULE adapter.cpp)
target_include_directories(my_adapter PRIVATE "$<TARGET_PROPERTY:mp::client,INTERFACE_INCLUDE_DIRECTORIES>")

add_executable(my_host main.cpp)
target_link_libraries(my_host PRIVATE mp::client)

if(WIN32)
    target_link_libraries(my_adapter PRIVATE mp::runtime)
endif()
```

На Windows разместите `mp_game.dll` рядом с EXE при использовании нативного рантайма. [Интерфейсы Windows](windows-integration.md)

## Старт Windows из игры или мода

Подключите `mp/adapter/windows_launch.hpp` и слинкуйте хост с `mp::client`. В точке входа игры вызовите `mp::parse_adapter_launch(argc, argv)`. Передайте полученный `module` в `AdapterClient::load`, а адрес, порт и ник — в `connect`. Из `ClientCallbacks::connected` вызовите `signal_ready()` и обработайте его результат. Прямой запуск без имени события также поддерживается. Пример находится в `sdk/examples/game_adapter/main.cpp`.

`AdapterClient::connect` принимает числовой IPv4. Разрешите доменное имя заранее вне игрового потока, если его задаёт приложение.

## Поток и данные

`start` вызывается до подключения к серверу. Как только требуется очистка, адаптер записывает контекст, даже если `start` вернёт ошибку. После `MP_OK` контекст должен быть ненулевым. Хост вызывает `tick`, а из `ClientSession` передаёт события мира и сущностей. Создание локального мира идёт до оповещения приложения о подключении. При смене мира и отключении хост сначала освобождает удалённые сущности. Храните копии данных и сопоставление сетевых ID с локальными объектами.

В `state` хост отправляет последнее состояние, прочитанное через `read_state`. В `input` модуль с нужной частотой отдаёт очередную выборку команды через `read_input`. Значение 0 означает отсутствие выборки. После отказа очереди SDK или симуляции выборка отбрасывается. Команда ограничена доступной ёмкостью выходного буфера. `simulate_input` вызывается для предсказания и повторного проигрывания. Результат зависит только от аргументов. Скорректированное состояние приходит в `local_state` вместе с номером последней обработанной сервером команды. Серверный алгоритм подключается через C++ `ServerConfig::simulate_input`.

Штатное отключение выполняется через `disconnect` с последующими `tick` до callback приложения. `shutdown` закрывает оставшуюся сессию, вызывает `stop` и выгружает DLL. Если `stop` вернул ошибку, повторите `shutdown` на том же потоке. При уничтожении хоста после неустранённой ошибки ссылка загрузчика сохраняется до завершения процесса. Колбэки синхронные, исключения и повторный вход в методы жизненного цикла запрещены.

## Sandbox

Файлы проверочного модуля и хоста находятся в `sdk/examples/game_adapter/`. Режим движения выбирается сервером. Тестируемый Windows EXE дополнительно предоставляет адаптеру собственный байт данных и проверяет его изменение и восстановление.

На macOS подставьте имя модуля из каталога сборки.

```sh
python3 tests/sandbox_smoke.py build/macos --adapter build/macos/sdk/examples/game_adapter/mp_sandbox_adapter.so
python3 tests/sandbox_smoke.py build/macos --adapter build/macos/sdk/examples/game_adapter/mp_sandbox_adapter.so --input
```

Сценарий Windows проверяет тот же хост через [лаунчер](../launcher/docs/launch.md#проверка-windows).
