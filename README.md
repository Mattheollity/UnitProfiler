# UnitProfiler

UnitProfiler is a C++17 library for tracing nested operations, checkpoints, and memory usage in MPI applications. Each worker rank sends events to one recorder rank. The recorder maintains a separate stack for each worker and writes a single trace file.

**Communication is one-way.** Even `memcheck()` writes its result to the trace. Workers never wait for a reply, although a blocking `MPI_Send` can still affect timings.

## Build and install

You need a C++17 compiler, CMake 3.16 or later, and an MPI installation with development headers and an MPI launcher. The commands below use a single-configuration CMake generator and an MPI launcher that supports multiple programs in one job.

Run these commands from the UnitProfiler repository root.

```sh
export UNITPROF_PREFIX="$HOME/.local/unitprofiler"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
cmake --install build --prefix "$UNITPROF_PREFIX"
```

## Quick start

Create the following three files in a separate application directory. Keep `UNITPROF_PREFIX` set in your shell.

### 1. Instrument the application

**`main.cpp`**

```cpp
#include <profiler.hpp>
#include <vector>

int main() {
    unitprof::Profiler profiler;
    auto solver = profiler.block("solver");

    profiler.sop("step");
    solver.sop("solve");

    {
        std::vector<double> matrix(1024);
        solver.alloc("matrix", matrix.size() * sizeof(double));
        solver.flag("Matrix ready");
        solver.memcheck("solve");
    }
    solver.free("matrix");

    solver.eop("solve");
    profiler.eop();
}
```

The vector owns the memory. The calls to `alloc()` and `free()` report its lifetime to the recorder. On a system with 8-byte doubles, the `memcheck` row reports 8192 bytes.

### 2. Link the installed package

**`CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.16)
project(Example LANGUAGES CXX)

find_package(UnitProfiler CONFIG REQUIRED)
option(UNITPROF_ENABLE "Enable profiling" ON)

add_executable(app main.cpp)
if(UNITPROF_ENABLE)
    target_link_libraries(app PRIVATE UnitProfiler::UnitProfiler)
else()
    target_link_libraries(app PRIVATE UnitProfiler::Disabled)
endif()
```

### 3. Choose the recorder rank

**`.unitprof`**

```text
enabled true
parent 2
output trace.log
buffer_lines 1024
exclude debug
```

Each rank reads `.unitprof` from its working directory. Make the same configuration available to every rank.

### 4. Build and run

Run from the application directory so the processes can find `.unitprof`.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH="$UNITPROF_PREFIX"
cmake --build build
mpiexec -n 2 ./build/app : -n 1 "$UNITPROF_PREFIX/bin/unitprof-recorder"
head trace.log
```

Ranks 0 and 1 run the application. Rank 2 runs the recorder. **The value of `parent` must match the recorder's rank in `MPI_COMM_WORLD`.** With this launch order, set `parent` to the number of workers.

## Configuration

Use one whitespace-separated key and value per line. Enclose paths and block labels containing spaces in double quotes. Lines beginning with `#` are comments.

| Key | Default | Meaning |
| --- | --- | --- |
| `enabled` | `true` | Set to `false` to suppress events at runtime. |
| `parent` | Required when enabled | Zero-based rank of the recorder in `MPI_COMM_WORLD`. |
| `output` | `trace.log` | Trace path on the recorder. Each run overwrites the previous file. |
| `buffer_lines` | `1024` | Positive number of event rows to buffer before writing. |
| `exclude` | None | Suppress one block by its exact label. Repeat the key to exclude more blocks. |

### Disable profiling

For a runtime switch, set `enabled false` and launch only the application. The profiler still reads the configuration and initializes MPI if needed.

To compile out profiling, select `UnitProfiler::Disabled` in the application. With the example above, run the following commands.

```sh
cmake -S . -B build -DUNITPROF_ENABLE=OFF
cmake --build build
mpiexec -n 2 ./build/app
```

The disabled implementation skips configuration and MPI initialization. Package discovery still requires MPI. If the application itself uses MPI, link `MPI::MPI_CXX` and manage MPI initialization independently.

The macros `UNITPROF_SOP`, `UNITPROF_EOP`, `UNITPROF_ALLOC`, `UNITPROF_FREE`, `UNITPROF_FLAG`, and `UNITPROF_MEMCHECK` also skip argument evaluation in disabled builds. Pass the profiler or block as the first argument, as in `UNITPROF_SOP(solver, "solve")` and `UNITPROF_EOP(solver)`. Keep application side effects outside these macros.

## Profiler API

Include `<profiler.hpp>` and create one root `unitprof::Profiler` per worker rank. Its block label is `global`. Use a single calling thread per rank.

| Call | Effect |
| --- | --- |
| `p.block("solver")` | Returns a profiler with the given block label and shared configuration. |
| `p.sop("solve")` | Pushes an operation onto the rank's stack. |
| `p.eop()` | Closes the top operation. |
| `p.eop("solve")` | Closes all nested operations and the nearest active operation named `solve`. |
| `p.flag("Matrix ready")` | Records a timestamped message without changing the stack. |
| `p.alloc("matrix", bytes)` | Registers an allocation in the current block. |
| `p.free("matrix")` | Removes the latest live allocation with this block label and variable name. |
| `p.memcheck("solve")` | Logs the live bytes allocated since entry into the nearest active `solve`, including nested calls. |

All enabled blocks on a rank share one stack. Operation lookup uses the name alone, so a named `eop()` can close operations across blocks. An empty name in `eop("")` has the same effect as `eop()`. Other names, labels, and messages must be nonempty and fit on one line.

## Reading the trace

The recorder writes a space-separated text file with quoted block and operation fields. A named `eop()` that closes several operations produces one `end` row per operation, innermost first.

| Column | Meaning |
| --- | --- |
| `rank` | Worker rank in `MPI_COMM_WORLD`. |
| `time_s` | Worker-local `MPI_Wtime()` timestamp in seconds, sampled before sending. |
| `event` | `start`, `end`, `alloc`, `free`, `flag`, or `memcheck`. |
| `depth` | Stack depth after entry, before exit, or at the time of an observation. |
| `block` | Block label associated with the event or the operation being closed. |
| `operation` | Operation name, variable name, or checkpoint message. |
| `duration_s` | Elapsed seconds on an `end` row, including nested operations. |
| `bytes` | Allocation size, released size, or the result of `memcheck()`. |
| `delta_bytes` | Change in total live bytes on the rank between entry and exit. Can be negative. |
| `peak_bytes` | Total live bytes at entry on a `start` row and the highest rank-wide total during the operation on an `end` row. |

Memory figures cover only allocations explicitly reported by the application. For example, suppose a rank enters an operation with 100 live bytes, allocates 20 more, then releases the original 100. A `memcheck()` before exit reports **20 bytes**. The `end` row reports **−80 bytes** of change and a **120-byte** peak.

Rows from different ranks can interleave. Worker clocks may differ, so use timestamps from the same rank for elapsed-time comparisons. The recorder closes the file after each batch and flushes the remaining rows on normal completion. An abrupt shutdown can lose buffered rows.

## MPI integration

- The recorder belongs to `MPI_COMM_WORLD` and does not join application collectives. **Use a communicator that excludes the recorder for worker collectives**, including barriers and reductions.
- Workers send profiling messages to the recorder with tag `0` on `MPI_COMM_WORLD`. Keep unrelated traffic to the recorder on a separate communicator.
- If the profiler initializes MPI, the last profiler copy or block on that rank finalizes it. If the application initializes MPI, destroy all profiler objects before calling `MPI_Finalize()`.
- Each worker sends `DONE` when its last profiler object is destroyed. The recorder waits for every other rank, so each worker must create a profiler and complete its lifetime.
- Invalid configuration or event data can raise `unitprof::ProfilingError`. The recorder detects unmatched exits, unclosed operations, unknown allocations, and memory checks for inactive operations. The standalone recorder reports fatal errors and calls `MPI_Abort`.

## CMake targets

| Target | Purpose |
| --- | --- |
| `UnitProfiler::UnitProfiler` | Worker-side profiling library. |
| `UnitProfiler::Disabled` | Header-only implementation with profiling disabled. |
| `UnitProfiler::Recorder` | Recorder library for applications that supply their own `main()`. |
| `UnitProfiler::RecorderWithMain` | Standalone executable target. The installed binary is `unitprof-recorder`. |

To use a build tree directly, configure the application with `-DUnitProfiler_DIR=/absolute/path/to/UnitProfiler/build`.

### Embed the recorder

Link both libraries to run the worker and recorder roles from the same executable.

```cmake
find_package(UnitProfiler CONFIG REQUIRED)
target_link_libraries(app PRIVATE UnitProfiler::UnitProfiler UnitProfiler::Recorder)
```

The [embedded example](tests/consumer/embedded.cpp) initializes MPI and selects the role by comparing the current rank with `config.parent`. The recorder rank calls `unitprof::Recorder(size, config).listen(MPI_COMM_WORLD)`. Other ranks run the instrumented code.

With `parent 0`, launch the embedded example using `mpiexec -n 2 ./embedded`. Both ranks can share a CPU core. The recorder still needs its own rank because `listen()` blocks the calling thread until all workers finish.

## Run the tests

From the repository root, run the following commands with at least three MPI slots available.

```sh
cmake -S . -B build -DUNITPROF_BUILD_TESTS=ON
cmake --build build --parallel
(cd build && ctest --output-on-failure)
```

The [consumer project](tests/consumer/CMakeLists.txt) also demonstrates package discovery, disabled builds, and embedded recording.
