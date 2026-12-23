# Reports of Unlucky Orders as Tests

A search of the issues, pull requests and review comments of nasa/fprime from 2025-06-23 to 2026-12-22 gave 50 defects between threads. Two that I had worked on before (#6276, #6572) are not counted. The list is not in this repository. In 12 of them a second task has to act while a call of the first one is in progress or while it sleeps in one. Each of these has a directory here with a test. The other 38 have none: 15 need an unlucky order of whole calls, which a test on one thread can arrange, 18 are data races, which this library cannot show, and 5 need hardware or a service that it lacks.

The code under test has no hook and no added delay. If the defect is fixed on `devel`, `before.sh` brings the old code back. If `devel` still has it, a patch removes it.

```bash
examples/reports/run.py <F´ checkout> <new directory> 3993
```

This builds the test in a clone below the new directory, runs 2,000 seeds on 1, 2 and 3 cores with the defect and without it, and prints the counts. It needs the Python packages of F´ in `PATH` and a checkout of F´ ea3fc9362f0 with its history. With a later version a patch may not apply, and a failure whose line number has moved is counted as `in another way`. On macOS the new directory must not be below `/tmp`, because F´ does not build there. Several reports or `all` can be given. To repeat a run:

```bash
SIM_SEED=13 SIM_CORES=2 <new directory>/3993-before
```

The program is called `-before` with the old code, `-checkout` with the code as it is, and `-fix...` with a patch. #3888, #5435 and #6057 need `SIM_SCRIPT=<path>/ground.script` too.

## Results

Unmodified F´ ea3fc9362f0. The counts and first seeds were the same on macOS and on Ubuntu 26.04 with g++ 15.2, both on arm64. The two columns about threads are from macOS. Three numbers stand for 1, 2 and 3 cores. Without the defect all counts are 0. The last two lines have a note below.

| Report | What goes wrong | First seed | Failures of 2,000 | Real threads, of 2,000 | Thread sanitizer names the place | Needs this library |
|---|---|---|---|---|---|---|
| [#3888](https://github.com/nasa/fprime/issues/3888) | A send on descriptor -1 ends the program | 1, 5, 5 | 239, 192, 199 | 1,636 | no | no |
| [#3993](https://github.com/nasa/fprime/issues/3993) | Two tasks reconnect at once, and a send fails on a good link | 497, 13, 6 | 9, 299, 254 | 17 | no | yes |
| [#5198](https://github.com/nasa/fprime/issues/5198) | A file is removed while FileWorker reads it: assertion | 1, 2, 2 | 235, 1,833, 1,833 | 89 | no | yes |
| [#5435](https://github.com/nasa/fprime/issues/5435) | A closed link receives the bytes of another one | 14, 13, 27 | 218, 116, 112 | 17 | no | yes |
| [#5564](https://github.com/nasa/fprime/issues/5564) | A blocking send returns `FULL` | 3, 8, 1 | 423, 582, 711 | 1,621 | no | yes |
| [#5569](https://github.com/nasa/fprime/issues/5569) | A file grows while its checksum is made: assertion | 1, 1, 1 | 1,875, 1,897, 1,897 | 9 | no | no |
| [#5651](https://github.com/nasa/fprime/issues/5651) in `5651-open` | Open against close leaves an open link without a descriptor | none, 8, 6 | 0, 362, 298 | 11 | yes | yes |
| [#5651](https://github.com/nasa/fprime/issues/5651) in `5651-tlm` | `TlmGet` returns a value that was never written | 65, 65, 65 | 117, 175, 174 | 30 | yes | yes |
| [#5906](https://github.com/nasa/fprime/issues/5906) | A CANCEL during the reset of WasmSequencer: assertion | 1, 2, 2 | 698, 805, 799 | 24 | yes | yes |
| [#6295](https://github.com/nasa/fprime/issues/6295) | No wake-up when a priority is enabled again | 1, 1, 1 | 2,000, 1,994, 1,994 | 1,992 | no | no |
| [#6057](https://github.com/nasa/fprime/issues/6057) | A failed send closes the new connection | 1, 45, 45 | 1,811, 34, 16 | 0 | no | not counted |
| [#4513](https://github.com/nasa/fprime/issues/4513) | A directory is removed between `mkdir` and `opendir` | none | 0, 0, 0 | 198 | no | not shown |

#6057 counts the unchanged code. With `fix-as-proposed.patch` the counts are the same, with `fix-with-counter.patch` they are 0. #4513 has no fix.

## A Test of Your Own

A test is an executable that starts its tasks with `Os::Task`, lets them meet, and returns 1 if the result is wrong. An assertion or a deadlock ends it as well. Put it into a project that uses the library, for example as `RaceTest/RaceTest.cpp`:

```cpp
#include "Fw/Types/String.hpp"
#include "Os/Mutex.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"

static Os::Mutex s_mutex;
static U32 s_count = 0;

static void increment(void*) {
    s_mutex.lock();
    const U32 count = s_count;
    s_mutex.unlock();
    // The defect: here the other task can count too
    s_mutex.lock();
    s_count = count + 1;
    s_mutex.unlock();
}

int main() {
    Os::init();
    Os::Task tasks[2];
    for (Os::Task& task : tasks) {
        (void)task.start(Os::Task::Arguments(Fw::String("increment"), increment, nullptr, 10));
    }
    for (Os::Task& task : tasks) {
        (void)task.join();
    }
    return (s_count == 2) ? 0 : 1;
}
```

Register it in `RaceTest/CMakeLists.txt`, and add the directory in the `CMakeLists.txt` above it with `add_fprime_subdirectory("${CMAKE_CURRENT_LIST_DIR}/RaceTest")`:

```cmake
register_fprime_executable(
    RaceTest
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/RaceTest.cpp"
  DEPENDS
    Os
)
```

Generate and build as in the [quick start](../../README.md#quick-start). A test without a connection needs no script:

```
$ lib/fprime-simulated-os/fprime-simulated-os/Os/Simulated/tools/seeds.sh 1 100 build-fprime-simulated/bin/Darwin/RaceTest
seed 10: exit code 1, end="exit"
seed 43: exit code 1, end="exit"
seed 69: exit code 1, end="exit"
3 of 100 seeds
```

- A task can be delayed by `SIM_CHARGE_US`, 100 ms by default, at any call. A test that expects something within a shorter time fails without a defect.
- A loop that waits must call `Os::Task::delay` or another service, or it never ends.
- A test that connects the ports of components itself, instead of using a topology, needs a build with `-DCMAKE_CXX_FLAGS=-DFW_DIRECT_PORT_CALLS=0`, as the tests here.
- Tests can also be a library of their own, as this directory is. Its `library.cmake` can only add directories below its own.

## Limits

- The tests were written with knowledge of the reports, and the delays and priorities around the code under test were chosen for them. They show that such a report can be repeated, not that this library would have found the defect.
- Real threads show the defects too, on 8 cores at a load average of 120 to 330. #6057 appeared only in 1 of 2,000 runs of an earlier build. They cannot repeat a hit without a recorder such as rr, and the counts change with the load. `--real-threads` runs the tests this way. The thread sanitizer had 200 runs of each test on macOS, in a separate build. For #3993 it names the defect of #5651. Upstream found #5435 with it on Linux.
- #3888 needs no library because it failed in 200 of 200 runs on real threads with `Drv.TcpServer`. #6295 needs only a receiver that sleeps, and #5569 only one thread that makes the checksum of `/dev/zero`. #3888 and #3993 have one mechanism.
- `devel` still has the behavior of #5435, #5564 and #6295, and their patches were written for these tests. #5564 settled the matter in the documentation, which allows `FULL` after losing every attempt; the patch blocks without a bound, which it rejects. #6295 asks whether the wake-up is expected.
- #5435 and #5651 (`5651-open`) report a race without a failure. The failure that the test looks for was chosen here.
- #6057: The new connection gets the descriptor number of the old one. Closing only if the number is unchanged, as a review comment proposes, therefore changes nothing. The test sees that the new connection is closed, not which call did it.
- #4513: `mkdir` and `opendir` are in one call of Os::Directory, which the simulator never interrupts.
- #5906 runs without the WebAssembly interpreter, which needs Rust. The defect is in the C++ code around it, and `5906/cargo` puts a stub in its place.
- `before.sh` of #3888, #3993, #5198 and #5651 (`5651-tlm`) takes back later changes to the same files as well.
- In #3888 another 8, 316 and 237 runs fail in another way, nearly all with the same assertion before the first connection is lost.
- Seeds belong to an executable. Another version of F´, or a host where a test makes other calls, may need other seeds. x86 was not tried.
