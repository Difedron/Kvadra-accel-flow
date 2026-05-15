# Kvadra Accel Flow

Тестовое задание в команду **kvadraOS Desktop (Команда 3)**.

Kvadra Accel Flow — набор C++17-сервисов для передачи, валидации и обработки данных акселерометра. Система состоит из трех процессов:

- **Node A** генерирует или считывает данные акселерометра с частотой около 50 Гц и отправляет их на сервер.
- **Server** принимает подключения, проверяет API-ключ, отбрасывает подряд идущие дубликаты и пересылает валидные данные между узлами.
- **Node B** получает валидные пакеты, вычисляет модуль вектора ускорения и отправляет результат обратно.

Основной исполняемый профиль в репозитории — Linux TCP/JSON: обычные IPv4 TCP-сокеты, newline-delimited JSON, API-key authentication и автоматическое переподключение клиентов.

## Архитектура

```mermaid
sequenceDiagram
    participant A as Node A
    participant S as Server
    participant B as Node B

    A->>S: hello(version, role=node_a, api_key)
    B->>S: hello(version, role=node_b, api_key)
    loop 50 Hz
        A->>S: accel(timestamp, x, y, z)
        S->>S: фильтрация подряд идущих дубликатов x/y/z
        S->>B: accel(timestamp, x, y, z)
        B->>B: sqrt(x*x + y*y + z*z)
        B->>S: module(timestamp, module)
        S->>A: module(timestamp, module)
        A->>A: запись timestamp,module в accel_module.log
    end
```

Сервер поддерживает одно активное подключение Node A и одно активное подключение Node B. Если узел переподключается, новое соединение заменяет старое. Оба клиента автоматически пытаются восстановить связь после сетевых ошибок.

## Что реализовано

- TCP/JSON-протокол с сообщениями, разделенными символом `\n`.
- Полный поток `Node A -> Server -> Node B -> Server -> Node A`.
- Фильтрация подряд идущих дубликатов на сервере.
- Вычисление `sqrt(x² + y² + z²)` на Node B.
- Запись результата на Node A в файл `accel_module.log`.
- Поле `version` во всех сообщениях и явная проверка версии протокола.
- API-ключ в первом сообщении соединения.
- Конфигурация через `key=value` файлы и переопределение параметров через CLI.
- Unit-тесты протокола и фильтра дубликатов.
- Скрипт генерации CA и сертификатов для TLS/mTLS-профиля.
- `proto/accelerometer.proto` для gRPC/Protocol Buffers-профиля.

## Сверка с ТЗ

| Пункт ТЗ | Статус | Где смотреть |
| --- | --- | --- |
| Три узла: Node A, Server, Node B | Выполнено | `src/apps/node_a_main.cpp`, `src/apps/server_main.cpp`, `src/apps/node_b_main.cpp` |
| Node A формирует `timestamp`, `x`, `y`, `z` с частотой около 50 Гц | Выполнено для Linux-эмуляции | `SensorEmulator`, параметр `frequency_hz` |
| Сервер принимает данные от Node A | Выполнено | `RelayServer::read_from_node_a` |
| Сервер отбрасывает подряд идущие дубликаты | Выполнено | `DuplicateFilter`, параметр `duplicate_precision` |
| Сервер пересылает валидные данные на Node B | Выполнено | `RelayServer::forward_to(ClientRole::NodeB, ...)` |
| Node B вычисляет `sqrt(x² + y² + z²)` | Выполнено | `NodeBService::connect_and_process` |
| Node B отправляет результат обратно на сервер | Выполнено | `serialize_module(response)` |
| Сервер пересылает результат на Node A | Выполнено | `RelayServer::read_from_node_b` |
| Node A пишет результат в файл | Выполнено | параметр `log_file`, формат `timestamp,module` |
| TCP-сокеты IPv4 и JSON newline protocol | Выполнено | `Socket`, `LineReader`, `protocol.cpp` |
| Одновременная работа одного Node A и одного Node B | Выполнено | отдельный thread на подключение и writer-очереди |
| Информативное логирование | Выполнено | `logger.cpp`, логи подключений, ошибок и security-событий |
| Поддержка версии протокола | Выполнено | поле `version`, проверка `kProtocolVersion` |
| API-ключ на уровне приложения | Выполнено | handshake-сообщение `hello` |
| Автоматическое переподключение клиентов | Выполнено | циклы reconnect в Node A и Node B |
| Настраиваемая частота сенсора | Выполнено | `frequency_hz` в `configs/node_a.conf` |
| Unit-тесты | Выполнено | `tests/protocol_tests.cpp` |
| Android NDK | Подготовлена переносимая C++-основа и инструкция интеграции | `android/README.md` |
| gRPC / Protocol Buffers | Подготовлен protobuf-контракт, runtime не включен в текущую сборку | `proto/accelerometer.proto` |
| TLS / mTLS | Подготовлена генерация сертификатов, встроенный TLS-транспорт не включен | `scripts/generate_certs.sh` |
| Демонстрационный скрипт | Выполнено для локального Linux-профиля | `scripts/run_demo.sh` |

## Протокол

Каждое сообщение — один JSON-объект, завершенный `\n`.

Handshake:

```json
{"version":1,"type":"hello","role":"node_a","api_key":"local-demo-secret-change-me"}
```

Пакет акселерометра:

```json
{"version":1,"type":"accel","timestamp":1712938123456,"x":0.123000,"y":9.807000,"z":0.045000}
```

Ответ с модулем ускорения:

```json
{"version":1,"type":"module","timestamp":1712938123456,"module":9.808000}
```

Логика совместимости простая и предсказуемая: сервисы принимают `version=1`, игнорируют неизвестные дополнительные поля и отклоняют неподдерживаемые версии. Это позволяет добавлять новые поля без поломки текущего обмена.

## Сборка для Linux

Требования:

- Linux или macOS с POSIX-сокетами
- CMake 3.16+
- GCC или Clang с поддержкой C++17

Команды из корня репозитория:

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
```

После сборки доступны:

- `build/accel_server`
- `build/accel_node_a`
- `build/accel_node_b`
- `build/protocol_tests`

## Сборка для Android NDK

Общий код `src/common` не зависит от Linux entry point-ов и может собираться Android NDK toolchain. Для сборки native executable через CMake:

```bash
export ANDROID_NDK_HOME=/path/to/android-ndk-r26

cmake -S . -B build-android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-30 \
  -DACCEL_BUILD_TESTS=OFF

cmake --build build-android-arm64 -j
```

Рекомендуемый production-вариант для Android — минимальное приложение с Foreground Service:

1. Создать Android-проект в Android Studio.
2. Подключить этот репозиторий как native CMake-модуль или перенести `src/common` в `app/src/main/cpp`.
3. В `app/build.gradle` указать `externalNativeBuild.cmake.path`.
4. Загружать библиотеку через `System.loadLibrary(...)`.
5. Передавать в C++ `host`, `port`, `api_key` и директорию для `accel_module.log`.

Пример Gradle-фрагмента:

```kotlin
android {
    defaultConfig {
        minSdk = 30
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
            }
        }
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
        }
    }
}
```

## Запуск

Откройте три терминала.

Терминал 1:

```bash
./build/accel_server --config configs/server.conf
```

Терминал 2:

```bash
./build/accel_node_b --config configs/node_b.conf
```

Терминал 3:

```bash
./build/accel_node_a --config configs/node_a.conf
```

Короткий запуск Node A на 200 сэмплов:

```bash
./build/accel_node_a --config configs/node_a.conf --samples 200 --log_file demo_logs/accel_module.log
```

Полный локальный сценарий одной командой:

```bash
bash scripts/run_demo.sh
```

Файл результата содержит CSV-строки формата:

```text
timestamp,module
```

## Конфигурация

Сервисы читают простые `key=value` файлы. Любой параметр можно переопределить из командной строки.

Server:

```ini
port=5050
api_key=local-demo-secret-change-me
duplicate_precision=3
```

Node A:

```ini
host=127.0.0.1
port=5050
api_key=local-demo-secret-change-me
frequency_hz=50
duplicate_every=25
samples=0
log_file=accel_module.log
```

Node B:

```ini
host=127.0.0.1
port=5050
api_key=local-demo-secret-change-me
max_packets=0
```

Для запуска вне локального окружения замените `api_key` на длинную случайную строку и укажите одинаковое значение в конфигурации всех трех сервисов.

## Фильтрация дубликатов

Сервер отбрасывает только подряд идущие дубликаты от Node A. Пакет считается дубликатом, если его `x`, `y` и `z` совпадают с предыдущим принятым пакетом после округления до `duplicate_precision` знаков. Значение по умолчанию — `3`, что соответствует TCP/JSON-профилю.

`timestamp` не участвует в сравнении: повторившиеся значения датчика остаются повтором даже при новой метке времени.

## Выбор сериализации

JSON выбран для TCP-профиля, потому что он прозрачен в логах, легко проверяется стандартными инструментами и без проблем покрывает поток 50 Гц. Формат newline-delimited JSON упрощает framing: читатель сокета накапливает байты до `\n` и получает целое сообщение без бинарного префикса длины.

Альтернативы:

- **Protocol Buffers** — компактнее и строже типизированы; хорошо подходят для gRPC-профиля. Контракт подготовлен в `proto/accelerometer.proto`.
- **MessagePack / CBOR** — бинарные JSON-подобные форматы; полезны при жестких ограничениях по трафику, но менее удобны для ручной диагностики.
- **Cap'n Proto** — сильный вариант для низколатентных zero-copy систем, но избыточен для текущей частоты и размера сообщений.

## Безопасность

Проверка API-ключа выполняется в первом сообщении соединения. Если ключ не совпадает, сервер пишет security-событие в лог и закрывает соединение до приема данных.

Генерация сертификатов:

```bash
bash scripts/generate_certs.sh certs
```

Скрипт создает локальный CA и сертификаты для server, Node A и Node B. TCP-сервисы можно запускать за TLS-терминатором вроде `stunnel`; для gRPC/mTLS-профиля в репозитории подготовлен protobuf-контракт.

## Android NDK

Общий код в `src/common` отделен от Linux entry point-ов и может использоваться из Android NDK-обертки. Рекомендуемый вариант запуска на Android:

1. Минимальное Android-приложение с Foreground Service.
2. Нативная часть собирается через Android Studio CMake и NDK r26+.
3. Java/Kotlin-слой вызывает `System.loadLibrary(...)`.
4. В C++ передаются host, port, API key и путь к директории для `accel_module.log`.
5. Для реального датчика `SensorEmulator` заменяется реализацией на Android Sensor NDK API.

Подключение заголовка датчиков:

```cpp
#include <android/sensor.h>
```

Если прямой запуск native binary через `adb shell` ограничен SELinux, сетевой код и доступ к датчикам лучше выполнять внутри процесса Android-приложения. Если доступ к реальному датчику недоступен, эмуляция сохраняет тот же протокол и поведение серверной фильтрации.

## SELinux на Android

При запуске отдельного native executable через `adb shell` Android может ограничить доступ к датчикам или сетевым операциям политиками SELinux. Поддерживаются три практичных сценария:

- **Foreground Service через Java/Kotlin-обертку** — предпочтительный вариант. Процесс приложения получает обычные Android-разрешения, а C++-код вызывается через JNI.
- **Root-эмулятор** — подходит для локальной проверки native executable:

```bash
adb root
adb shell setenforce 0
adb push build-android-arm64/accel_node_a /data/local/tmp/
adb shell chmod +x /data/local/tmp/accel_node_a
adb shell /data/local/tmp/accel_node_a --host SERVER_IP --port 5050
```

- **Эмуляция датчика** — текущий `SensorEmulator` генерирует поток `x/y/z` с заданной частотой и полностью сохраняет сетевой протокол.

## Структура

```text
src/common/          общий протокол, сокеты, конфиг, логирование, фильтрация
src/apps/            entry point-ы server, Node A и Node B
configs/             локальные конфигурации запуска
proto/               gRPC/protobuf-контракт
scripts/             локальный сценарий и генерация сертификатов
tests/               тесты протокола и duplicate-фильтра
android/             заметки по Android NDK-интеграции
```
