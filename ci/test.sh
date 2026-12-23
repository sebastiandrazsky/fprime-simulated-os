#!/bin/bash
# ci/test.sh <F Prime checkout> <new build directory>
#
# Runs the unit tests of this library, and then the tests that F Prime has for its Os services on the simulated ones.
# Needs the checkout with its submodule googletest, and the Python packages of its requirements.txt in PATH.
set -euo pipefail
library="$(cd "$(dirname "$0")/.." && pwd)"
fprime="$(cd "$1" && pwd)"
mkdir "$2"
build="$(cd "$2" && pwd)"
semaphore=PosixCountingSemaphoreTest
[ "$(uname -s)" = Darwin ] && semaphore=DarwinCountingSemaphoreTest

# run <ON|OFF> <tests...>: builds the tests with or without the option and runs each in an empty directory. With the
# option there are no sanitizers, because the queue test makes a million calls, and because tasks are fibers only then.
run() {
    local option="$1" cache="$build/$1" test sanitizers=ON
    [ "$option" = ON ] && sanitizers=OFF
    shift
    cmake -G Ninja -S "$fprime" -B "$cache" -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
        "-DFPRIME_LIBRARY_LOCATIONS=$library" "-DFPRIME_USE_SIMULATED_OS=$option" \
        "-DENABLE_SANITIZER_ADDRESS=$sanitizers" "-DENABLE_SANITIZER_LEAK=$sanitizers" \
        "-DENABLE_SANITIZER_UNDEFINED_BEHAVIOR=$sanitizers"
    ninja -C "$cache" -j "${JOBS:-4}" "$@"
    for test in "$@"; do
        mkdir -p "$cache/run/$test"
        # The tasks of PosixTaskTest wait in loops without a delay, which needs tasks that share the cores
        (cd "$cache/run/$test" && SIM_MODE=$([ "$test" = PosixTaskTest ] && echo shared || echo fifo) \
            "$cache/bin/$(uname -s)/$test")
    done
}

run OFF SimulatedKernelTest SimulatedHostTest SimulatedRawTimeTest
run ON SimulatedHostTest SimulatedRawTimeTest SimulatedConditionTest PosixMutexTest "$semaphore" PriorityQueueTest \
    PosixTaskTest PosixFileTest PosixFileSystemTest PosixDirectoryTest
echo "All tests passed"
