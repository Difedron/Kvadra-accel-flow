# Заметки по Android NDK-интеграции

Переносимый C++-код в `src/common` намеренно отделен от Linux entry point-ов. Android-обертка может напрямую переиспользовать протокол, сокеты, JSON и эмулятор датчика.

Рекомендуемая интеграция:

1. Создать минимальное Android-приложение с Foreground Service.
2. Собирать нативную часть через Android Studio CMake и NDK r26+.
3. Загружать shared library из Java/Kotlin через `System.loadLibrary(...)`.
4. Передавать host, port, API key и output directory из Android-слоя в C++.
5. Для реального датчика заменить `SensorEmulator` реализацией на Android Sensor NDK:

```cpp
#include <android/sensor.h>
```

Если прямой запуск native binary через `adb shell` ограничен SELinux, доступ к сокетам и датчикам лучше держать внутри процесса Android-приложения. Если датчик недоступен в целевом окружении, текущий `SensorEmulator` сохраняет тот же сетевой pipeline и детерминированное поведение.
