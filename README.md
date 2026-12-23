# fprime-simulated-os

An F´ library that runs an existing deployment on a Linux or macOS host in one process, in virtual time, and under a thread schedule that is drawn from a seed. Each schedule is one that the task priorities allow on a given number of cores. The same seed gives the same run.

It is a test tool for defects that depend on the order of tasks: run many seeds, then repeat the one that failed. Components and topologies are compiled unmodified. It must not be flown.

## Quick Start

The library needs F´ `devel` from 2026-12-04 or later ([nasa/fprime#6456](https://github.com/nasa/fprime/pull/6456)). No release up to v4.4.2 contains this change. `fprime-bootstrap` gives a new project the latest release, so check out `devel` in `lib/fprime` first and install its `requirements.txt`. The deployment must talk to the ground through `Drv.TcpClient`. In the root of the project:

```bash
git submodule add https://github.com/sebastiandrazsky/fprime-simulated-os lib/fprime-simulated-os
```

List it in `settings.ini`. The usual builds stay as they are, except that their version strings name the library and a unit test build gets three more tests:

```ini
library_locations: ./lib/fprime-simulated-os
```

Build the deployment a second time, in a build cache of its own, and start it from there. The output of `generate` must contain `Adding Library: Os_Simulated_Kernel`. If it does not, the library is not listed in `settings.ini`. `build-artifacts` holds whichever build came last, so build the usual one again before you use it with `fprime-gds`.

```bash
fprime-util generate --build-cache "$PWD/build-fprime-simulated" -DFPRIME_USE_SIMULATED_OS=ON
fprime-util build --build-cache "$PWD/build-fprime-simulated"
```

Write a script for the ground station and run 2,000 seeds. In this script the ground link breaks after 10.5 s and the deployment gets a `SIGINT` after 26.5 s of virtual time. Without an `end` a run does not stop:

```bash
printf '10500000 cut 0\n26500000 end\n' > cut.script
SIM_SCRIPT=cut.script lib/fprime-simulated-os/fprime-simulated-os/Os/Simulated/tools/seeds.sh 1 2000 \
    build-fprime-simulated/bin/*/MyDeployment -a 127.0.0.1 -p 50000
```

This is the name for a deployment in the root of the project. For one in `MyProject/` it is `MyProject_MyDeployment`; `ls build-fprime-simulated/bin/*` shows it.

`seeds.sh` prints nothing while the runs pass. One run takes about 0.1 s of processor time.

## A Failing Run

`seeds.sh` prints one line for each run that failed, had no connection at the end or ended with a silent link. This is the output on macOS for a deployment as `fprime-util new --deployment` creates it, with F´ at ea3fc9362f0:

```
seed 438: exit code 0, end="exit" link=STALLED
seed 638: exit code 0, end="exit" link=STALLED
...
5 of 2000 seeds
```

Here `Svc.ComStub` loses the ready signal of a new connection, or reports it before the failure of the old one. This is [nasa/fprime#6684](https://github.com/nasa/fprime/issues/6684). With the fix offered there, the command printed `0 of 2000 seeds` on macOS, on two and on three cores.

To repeat one, start the deployment with the same settings in an empty directory, here a new directory `run` in the project. A run that aborts or deadlocks prints the state of all tasks, and every run ends with a summary:

```
$ mkdir run && cd run
$ SIM_SCRIPT=../cut.script SIM_SEED=438 ../build-fprime-simulated/bin/*/MyDeployment -a 127.0.0.1 -p 50000
...
SIM seed=438 cores=2 mode=fifo policy=legal ... trace=f36bcb7aa2075c5c ... virtual=27.339806972 end="exit" link=STALLED ... worstgap=16.097
```

`trace` is a hash of every call the tasks made. It is the same each time, and `SIM_TRACE=<file>` writes the calls themselves. A seed is tied to the executable: after a change of the sources, in another directory, with another version string or on another host, it may give another run. So your seeds may differ, and 2,000 seeds may show nothing. On Ubuntu the same command found only seed 950, an assertion in `Svc.ComAggregator`. With `SIM_CORES=3` it was 6 of 2,000 seeds on each.

`tools/locate.py` finds a random choice that the failure depends on. There may be others. It is started like the deployment:

```bash
SIM_SCRIPT=../cut.script SIM_SEED=438 ../lib/fprime-simulated-os/fprime-simulated-os/Os/Simulated/tools/locate.py \
    ../build-fprime-simulated/bin/*/MyDeployment -a 127.0.0.1 -p 50000
```

The [design document](fprime-simulated-os/Os/Simulated/docs/sdd.md) describes the execution model, all settings, the actions of the ground station and the trace.

## Examples

[examples/reports](examples/reports/README.md) has tests for 12 defects between threads that were reported to F´, and a script that runs them with and without the defect. It also shows how to write such a test for components or Os services without a deployment.

## Limits

- It replaces neither the thread sanitizer nor a run on the target. Code between two calls of the Os layer is never interrupted, and memory is sequentially consistent, so data races stay invisible. Neither this library nor the thread sanitizer finds an error that needs another task between two atomic operations, as in a queue without locks.
- Delays are assumed, not measured. By default one call in 100 takes up to 100 ms, however short its code is. The failures above need such delays: with `SIM_LONG=0`, which turns them off, none of the 2,000 seeds fails. On a target such a delay needs a cause that the priorities do not show, such as an interrupt or a page fault. How often a run fails here says nothing about how often it fails in flight.
- A run without a failure proves nothing about other schedules. They are sampled, not enumerated.
- The only modeled device is a TCP client. TCP servers, UDP, serial ports and interrupts are not. A UDP socket ends the run with an error message. A TCP server gets no connection, and `link=NONE` tells so.
- Defects that depend on input data or faults rather than on order are found as well by a run in a fixed order (`SIM_POLICY=fixed`).
- Only tasks that were started with `Os::Task` may run. CPU affinity is ignored.
- Tested on arm64 only, with Apple clang on macOS and g++ 15.2 on Ubuntu 26.04.

## Related Work

[fprime-wsts](https://github.com/vincewoo/fprime-wsts) runs F´ deployments against simulated hardware, with faults, scenarios and recordings. Its stepped mode, which is still experimental, runs tasks in one repeatable order. Use it to test a deployment with its devices, and this library to vary the order of tasks. Exploring schedules is known from CHESS, which enumerates them, and from probabilistic concurrency testing and Shuttle, which draw them from a seed. On Linux, Hermit and `rr --chaos` do this for unmodified programs. The [design document](fprime-simulated-os/Os/Simulated/docs/sdd.md#9-related-work) says more about related work.

## Tests

`ci/test.sh <F´ checkout> <new build directory>` runs the unit tests of the library, and then the tests that F´ has for its Os services on the simulated ones.

## License

Apache-2.0, as F´. See [LICENSE.txt](LICENSE.txt) and [NOTICE.txt](NOTICE.txt). The headers and sources of the Os implementations, the selection headers, the build files and `RawTimeTests.cpp` were derived from those of F´, Copyright (c) California Institute of Technology. The patches in `examples/reports` quote F´ too.
