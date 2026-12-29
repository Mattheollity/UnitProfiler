# UnitProfiler

Черновая библиотека C++17 для MPI. Для сборки нужны CMake 3.16+ и MPI с заголовками для C++.

## Сборка и установка библиотеки

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix "$HOME/.local/unitprofiler"
```

## Подключение из корневого CMakeLists.txt приложения

```cmake
find_package(UnitProfiler CONFIG REQUIRED)
option(UNITPROF_ENABLE "Enable profiling" ON)
add_executable(app main.cpp)
if(UNITPROF_ENABLE)
  target_link_libraries(app PRIVATE UnitProfiler::UnitProfiler)
else()
  target_link_libraries(app PRIVATE UnitProfiler::Disabled)
endif()
```

Из каталога приложения выполните

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/.local/unitprofiler"
cmake --build build
```

Для подключения без установки укажите `-DUnitProfiler_DIR=/абсолютный/путь/к/UnitProfiler/build`. В режиме Disabled заголовок работает без MPI и без .unitprof. Сам пакет при конфигурации ищет MPI. Тест подключения пакета находится в tests/consumer.

## Запуск

```cpp
#include <profiler.hpp>

int main() {
    unitprof::Profiler p;
    p.sop("step");
    p.eop();
}
```

Запуск из каталога с файлом .unitprof

```sh
mpiexec -n 2 ./app : -n 1 "$HOME/.local/unitprofiler/bin/unitprof-recorder"
```

Здесь ранги 0 и 1 выполняют app, ранг 2 записывает события. Обязательная при включённой записи настройка `parent 2` задаёт ранг регистратора в MPI_COMM_WORLD. На каждом рабочем ранге создавайте один основной объект и любое число блоков. Всем процессам требуется одинаковая .unitprof. При отключении записи запускайте только приложение.

Профилировщик проверяет MPI при создании. Если он сам вызвал MPI_Init, то после уничтожения последней копии или блока вызывает MPI_Finalize. При внешней инициализации уничтожьте все объекты до вызова MPI_Finalize в приложении. После завершения MPI повторный запуск невозможен.

Регистратор ожидает завершения всех рабочих рангов. Он входит в MPI_COMM_WORLD и не участвует в вычислительных коллективных операциях. Для них приложение должно использовать собственный коммуникатор без регистратора. Все сообщения отправляются регистратору с тегом 0 без ожидания ответа.

Проверка из корня библиотеки

```sh
cmake -S . -B build -DUNITPROF_BUILD_TESTS=ON
cmake --build build
(cd build && ctest --output-on-failure)
```

## Настройки

```ini
enabled true
parent 2
output trace.log
exclude debug
```

Каждая строка содержит ключ и значение через пробел. Пути и метки с пробелами заключайте в двойные кавычки. Комментарий начинается с # в начале строки. Файл обязателен при сборке с профилированием. По умолчанию запись включена, файл trace.log перезаписывается. Повторяйте exclude для отключения отдельных блоков. Корневой блок называется global. При enabled false все ранги вычисляют, события не отправляются.

Сборка приложения из примера CMake выше с `-DUNITPROF_ENABLE=OFF` не читает конфигурацию и не резервирует ранг. Методы становятся заглушками. Макросы `UNITPROF_SOP(p, "step")`, `UNITPROF_EOP(p)` и `UNITPROF_EOP(p, "step")` дополнительно исключают вычисление аргументов.

## События

Блок p.block("solver") задаёт метку и фильтр событий. Все включённые блоки ранга используют один стек. Метки и имена однострочные. sop открывает операцию, eop() закрывает вершину, eop("name") закрывает стек до ближайшего совпадения включительно независимо от блока. Пустое имя в eop эквивалентно вызову без аргументов. При несовпадении или незакрытой операции регистратор выбрасывает ProfilingError и завершает задание через MPI_Abort.

Методы `solver.alloc("Matrix", 8192)` и `solver.free("Matrix")` сообщают о выделении и освобождении памяти. Они не управляют памятью приложения. Макросы UNITPROF_ALLOC и UNITPROF_FREE позволяют исключить вычисление аргументов при отключении библиотеки.

```text
SOP solver solve
ALLOC solver Matrix 8192
FREE solver Matrix
EOP solver
DONE
```

Имена с пробелами передаются в двойных кавычках. DONE отправляется при уничтожении последнего объекта. Регистратор ставит отметку MPI_Wtime при получении сообщения. Длительности включают влияние очереди сообщений. Последний столбец bytes содержит размер в байтах для alloc и ноль для остальных событий. Предполагается один вызывающий поток на ранг.
