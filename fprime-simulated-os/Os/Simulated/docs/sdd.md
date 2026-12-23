# Simulated OSAL Implementations

Os::Simulated runs an existing F´ deployment in one process of a development host, in virtual time and under a schedule that is drawn from a seed. The same seed gives the same run. Each run is one of the schedules that the [execution model](#2-execution-model) allows, so running many seeds searches for defects that depend on timing: deadlocks, lost wake-ups, assertions that need an unlucky preemption, and components that stop working after a fault of the link.

Components, topologies and the rest of the framework are compiled unmodified. The simulator is a host tool for testing. It allocates memory at run time, uses the C++ standard library and must not be flown.

## 1. Requirements

Requirement | Description | Verification Method
----------- | ----------- | -------------------
SIM-001 | A run shall depend only on the executable, its inputs and the `SIM_*` settings | Unit Test
SIM-002 | Before every call and before time moves, the cores shall be occupied by ready tasks of the highest effective priorities | Unit Test
SIM-003 | A step shall end when its task has received exactly the processor time charged for it, however often the task was preempted | Unit Test
SIM-004 | The code after a call shall be able to run later than the effect of the call, with other tasks acting in between | Unit Test
SIM-005 | A task that owns a mutex shall be at least as urgent as every task that waits for it, directly or through other mutexes | Unit Test
SIM-006 | A task shall become ready only through a call of another task or exactly at its deadline | Unit Test
SIM-007 | Waiting on a condition variable shall release the mutex and start to wait in one step | Unit Test
SIM-008 | A failure shall be reported with the virtual time, the running task, the number of the call and what every task waits for | Unit Test
SIM-009 | The trace shall name the model and its settings, and shall be recognizable as incomplete if it is cut | Unit Test
SIM-010 | The implementations shall pass the common tests of the Os services | Unit Test
SIM-011 | The host model shall lose, close, refuse, delay and restrict connections, and fail file operations, as the script says | Unit Test
SIM-012 | The implementations shall not be used unless the build selects them | Inspection
SIM-013 | With `SIM_MODE=fifo`, tasks of equal effective priority shall get cores in the order of `SCHED_FIFO` | Unit Test
SIM-014 | A task that was woken shall own nothing but a mutex for which it waited | Unit Test

## 2. Execution Model

A task alternates between two kinds of *step*. An *op step* ends when a call into the simulator takes effect. A *resume step* ends when the code of the task continues after that call. The code up to the next call then runs at a single moment and is never interrupted. The calls are those of Os::Task, Os::Mutex, Os::ConditionVariable, Os::CountingSemaphore, Os::RawTime and Os::File, and of the host functions listed in [section 4](#4-host-model).

Every step has a *charge*, the processor time that its task must receive before the step ends. It is drawn when the step begins. Virtual time moves only to the next end of a charge on a core or to the next deadline.

```
code | op step: charge | effect of the call | resume step: charge | code
                         ^ other tasks may act before and after this moment, but not within the effect or the code
```

There are `SIM_CORES` identical cores. The simulator decides anew which tasks occupy them at every *scheduling point*, before anything else happens: when a step has ended, when a task starts to wait, exits or becomes ready, when a mutex changes its owner, and when time has moved. A preempted task keeps the rest of its charge. Among the tasks that occupy cores and have received their charge, any one may act next.

Setting | Tasks on the cores
------- | ------------------
`SIM_MODE=fifo` | The ready tasks of the highest effective priorities. A task that becomes ready preempts a less urgent one at once. Equals stand in a line, as POSIX defines it for `SCHED_FIFO`: a task that becomes ready goes to its end, and one that was preempted to its front. A task never loses its core to an equal one. This is the default.
`SIM_MODE=priority` | As `fifo`, but the choice between equals is free. This covers round robin with time slices of any length, and other rules for equals. Os::Posix::Task asks for `SCHED_RR`.
`SIM_MODE=shared` | Any ready tasks. This is how Os::Posix::Task behaves without permission to use real-time priorities.

Setting | Charges | Free choices
------- | ------- | ------------
`SIM_POLICY=legal` | Uniform between 0 and 20 us. One call in `SIM_LONG` has a long charge, in one of its two steps with equal probability: a doubling of 20 us is drawn, then a value within it, up to `SIM_CHARGE_US`. | Uniform. Default.
`SIM_POLICY=pct` | As `legal` | The task of the highest rank. Ranks are random, and at `SIM_PCT` - 1 random steps the task whose step ends falls behind all tasks that have not fallen yet (probabilistic concurrency testing).
`SIM_POLICY=uniform` | 0 | Uniform
`SIM_POLICY=fixed` | 0 | The task that was started first. The seed then changes only `rand`, `random` and the script actions that draw numbers (`drop`, `close`, `half`, `partial` and `random`). Without these one run is enough.

> [!NOTE]
> With `SIM_MODE=fifo` the policies choose only among tasks on different cores that have received their charge at the same time. The schedules then differ by their charges.
>
> With uniform choices a task that is ready rarely stays without a core for long, because the choice is repeated at every scheduling point. `pct` reaches errors for which one task has to be kept waiting while another makes many calls. Run a part of the seeds with it, above all with `SIM_CORES=1`.

### 2.1 Priorities

The priority is the one passed to Os::Task::start, at least 1. It is not clamped to the range of the host. Larger numbers are more urgent, as on Linux and other POSIX systems. On a system with the opposite order, such as VxWorks, the configuration of the deployment has other numbers. The effective priority of a task is the maximum of its own and those of all tasks that wait for a mutex it owns, along the whole chain of owners. Os::Posix::Mutex asks for this protocol too, with `PTHREAD_PRIO_INHERIT`. Special values follow Os::Posix::Task:

Priority | In the model
-------- | ------------
`Os::Task::TASK_PRIORITY_DEFAULT` | The priority of the creating task. Os::Posix::Task leaves the thread attributes unset in this case, and on Linux a thread then inherits the scheduling of its creator.
`Os::Posix::TASK_PRIORITY_NON_REALTIME` | 0
The main task | 0, because the process is started without a real-time priority
The ground station of the host model | 256, above all tasks, and never charged. It stands for events outside the processor. With `SIM_MODE=shared` it does not compete with the tasks: it has a core of its own, with the number `SIM_CORES`.

### 2.2 Synchronization

* A mutex that is released passes to the most urgent waiter at once, as a mutex with priority inheritance does on Linux when somebody waits for it in the kernel. Of equals it is the one that waits longest, or with the other modes any of them.
* A notification makes the most urgent waiter ready, chosen in the same way, and nothing more. The task locks the mutex when it runs, by an ordinary call. Another task may lock it before and make the condition false again.
* A post adds a unit to the semaphore and makes the most urgent waiter ready. The task looks for the unit again when it runs. Another task may take it before.
* Suspending tasks is not supported, and the CPU affinity is ignored.

## 3. Modules

Module | Contents
------ | --------
`Os_Simulated_Kernel` | The execution model (`Kernel`) and the stacks of the tasks (`Context`). It knows neither the Os classes nor the host.
`Os_Simulated_Host` | The host model (`Host`)
`Os_Task_Simulated`, `Os_Mutex_Simulated`, `Os_CountingSemaphore_Simulated`, `Os_File_Simulated` | Os implementations on top of the kernel. Os::File, Os::FileSystem and Os::Directory work on the files of the host. Directories are read in alphabetical order.
`Os_Cpu_Simulated`, `Os_Memory_Simulated` | The stubs, so that the load of the host does not appear in telemetry
`Os_Simulated_Choice` | Configuration module that chooses the above. It exists only with `FPRIME_USE_SIMULATED_OS`.

Os::Queue and Os::RawTime keep the implementation that the platform chooses. Os::Generic::PriorityQueue is built on Os::Mutex and Os::ConditionVariable and is thereby simulated. Os::Posix::RawTime reads the clock of the host model.

Tasks run on fibers of a single thread. With `SIM_BACKEND=thread` each task has a thread of its own, of which one runs at a time. The runs are the same, but slower. Threads are the default in builds with the address or thread sanitizer. Code with `thread_local` variables needs `SIM_BACKEND=thread`, because all fibers share one set of these variables and read wrong values.

## 4. Host Model

Deployments also call the host directly. `Host.cpp` defines the following functions in the executable, where they take precedence over those of the C library:

Function | Behavior
-------- | --------
`clock_gettime`, `gettimeofday`, `time` | Virtual time with a resolution of 1 us, from 2026-01-01T00:00:00Z. All clocks show the same time.
`rand`, `random`, `srand`, `srandom` | One generator, which starts from `SIM_SEED`
`statvfs` | Constant free space
`timerfd_create`, `timerfd_settime`, `read` and `close` of such a timer | Linux only, for Svc::LinuxTimer: a timer in virtual time that one task reads. `read` of another descriptor is passed on to the C library.
`socket`, `connect`, `send`, `recv`, `shutdown`, `close`, `setsockopt` | A TCP client whose only peer is the scripted ground station. The address is ignored. A call that has begun on a connection stays with it, and as on Linux `close` does not wake it.

`SIM_SCRIPT` names the script of the ground station. Each line holds a time in microseconds, an action and its arguments. Lines that start with `#` are ignored.

Action | Effect
------ | ------
`up <hex>` | The ground sends bytes. They are lost if there is no connection.
`drop <us>` | The connection is reset and its receiver notices. Bytes that were not read yet are lost at both ends. New connections are refused for the given time. The loss comes after up to 63 delays, each as long as a random charge, so that it can fall into the activity that starts at the scripted time.
`cut <us>` | As `drop`, but the connection is lost at the next send, which notices
`close <us>` | The ground closes the connection in order. A receiver sees the end of the stream. The next `send` seems to succeed, and only the one after it reports the loss. If the ground has not read everything, the connection is reset at once. The argument has no effect.
`half <us>` | The ground closes its sending side only, and resets the connection after the given time. The start of this action, of `close` and of `drop` is delayed as described for `drop`.
`refuse <us>` | New connections are refused for the given time
`pause <us>` | The ground reads nothing for the given time
`rate <bytes>` | The ground reads so many bytes per second from now on. 0 is without a limit and the default.
`buffer <bytes>` | A connection holds at most so many bytes that the ground has not read, 65536 by default. A `send` that finds no room waits until there is some, the connection is lost, or `SO_SNDTIMEO` has passed.
`partial <count>` | Each of the next calls of `send` or `recv` that could move several bytes moves only a random part
`file <count>` | The next operations of Os::File fail without an effect: `write` and `preallocate` with `NO_SPACE`, `open`, `read` and `flush` with `OTHER_ERROR`
`random <us> <count>` | So many faults of the kinds `drop`, `cut`, `close`, `half`, `refuse`, `pause`, `partial` and `file`, at random times within the given duration. Which faults these are depends on the seed only, not on the schedule.
`end` | `SIGINT`, which is how the Ref deployment is shut down. Without a handler for it the run ends. The run fails if it lasts another 60 s. Without this line a deployment runs until it is stopped.

Errors are those of Linux: after a reset the first `send` or `recv` fails with `ECONNRESET`. Later calls of `send` fail with `EPIPE` and raise `SIGPIPE`, unless `MSG_NOSIGNAL` or `SO_NOSIGPIPE` is used. If the end of the stream came before the reset, there is no `ECONNRESET`.

`connect` waits without a core for a time that is drawn like a charge. So do the operations of Os::File when that time is longer than 20 us.

> [!NOTE]
> TCP servers and UDP are not modeled. A socket of another type than `SOCK_STREAM`, `SO_RCVTIMEO`, flags of `send` and `recv` other than `MSG_NOSIGNAL`, and `shutdown` of one direction end the run with an error message. Other socket options are accepted and have no effect. Not modeled either are lost or delayed packets below TCP, keep-alive, a peer that disappears without a reset, and signals that interrupt a call. The handler of `SIGINT` runs as a part of the ground station, not of a task.

## 5. Usage

The [README](../../../../README.md) shows how to add the library to a project. A build cache that is generated with `-DFPRIME_USE_SIMULATED_OS=ON` uses it. The option exists when the library is listed in `library_locations`, and it needs a build for the development host.

The library chooses its implementations after the platform and before the project. If the project itself chooses another implementation of tasks, mutexes or semaphores, CMake stops with an error, because tasks of one implementation cannot wait for mutexes of another.

The deployment is started as usual, with settings in the environment:

```bash
printf '10500000 cut 0\n26500000 end\n' > ../cut.script
SIM_SCRIPT=../cut.script SIM_SEED=1 SIM_CORES=2 ./MyDeployment -a 127.0.0.1 -p 50000
```

Variable | Meaning | Default
-------- | ------- | -------
`SIM_SEED` | Source of all random choices | 1
`SIM_CORES` | Number of cores | 2
`SIM_MODE` | `fifo`, `priority` or `shared` | `fifo`
`SIM_POLICY` | `legal`, `pct`, `uniform` or `fixed` | `legal`
`SIM_CHARGE_US` | Longest charge in microseconds | 100000
`SIM_LONG` | One call in this many has a long charge, 0 for none | 100
`SIM_PCT` | For `pct`: one more than the number of rank changes | 3
`SIM_PCT_STEPS` | For `pct`: number of calls among which the changes are drawn. Take the `points` of a run. | 100000
`SIM_SCRIPT` | Script of the ground station | A ground station that accepts every connection, reads everything and does nothing else. The run ends only if the deployment ends by itself.
`SIM_DOWN` | File that receives the downlink: time in microseconds and bytes in hexadecimal | None
`SIM_TRACE` | File that receives the trace | None
`SIM_UNTIL` | Continue as `fixed` after this many calls | Never
`SIM_BACKEND` | `fiber` or `thread` | See [section 3](#3-modules)

> [!IMPORTANT]
> Files are an input of the run. To repeat a run, start it in an empty directory, and let `SIM_TRACE` and `SIM_DOWN` name files outside of it: a deployment that lists its directory would find them there.

> [!WARNING]
> A run may only use tasks that were started with Os::Task. A call from any other thread ends the run with an error message.

## 6. Results

The last line on the standard error output summarizes the run:

```
SIM seed=1 cores=2 mode=fifo policy=legal L=100000 p=100 d=0 steps=0 trace=dead2c6ee9eacc2f order=7116ff8d7c1a7f10 output=2b6acc425e57fde5 points=9481 ...
```

`trace` is a hash of all events of the run and is computed with or without `SIM_TRACE`. `order` is a hash of the order of the calls on each object. It is equal for schedules that differ only in the order of independent calls, as long as the objects are in the executable. Others are numbered by first use, so their order counts too. `output` is a hash of what the deployment sent and wrote to files. `points` counts the calls. The fields from `link` on come from the host model. `link` is the state at the `end` of the script: `NONE` if there never was a connection, `DOWN` if there was none at that moment, `STALLED` if it had carried nothing down for more than 5 s, and otherwise `ok`. `worstgap` is the longest such silence. Time in which the ground does not read because of `pause` does not count.

Exit Code | Meaning
--------- | -------
74 | Wrong setting or script, or a use of the simulator that is not supported. The trace of such a run has no last line.
75 | Deadlock: no task can run and no deadline is pending, or tasks own and wait for mutexes in a cycle
76 | The run was not over 60 s after the end of the script
77 | One million calls were made without time passing, which happens to loops that poll without a delay under `uniform` and `fixed`
128 + n | Signal n, e.g. 134 for an assertion

If a run fails, a line that starts with `SIM AT` tells the number of calls made so far, the time, the task that was running and its last call. The lines after it tell what every task waits for, since when, and which task owns the mutex that it waits for. Objects in the executable are shown with their linker symbol.

### 6.1 Trace

The first line of a trace is `H 3 <cores> <longest charge in ns> <mode> <policy> <SIM_LONG> <SIM_PCT> <SIM_PCT_STEPS> <seed>`, with 0 for settings that the policy does not use. Each following line is an event: `<number> <time in ns> <task> <event>`. The main task and the ground station come first.

Event | Meaning
----- | -------
`new <priority> <name>` | The task was created
`charge <ns>` | A step begins, and this is its charge. A new task begins with a resume step, and a task that waits begins its resume step while it waits.
`on <core>` | The task gets a core
`off <core>` | The task loses its core to another one. There is no such line when it leaves the core by itself, at `block` and `op X`.
`op <letter> <object>` | A step ends. `R` continues after a call. The other letters are calls that take effect: `S` start, `X` exit, `J` join, `L` lock, `U` unlock, `W` wait, `N` notify one, `A` notify all, `G` take a unit of a semaphore, `P` post one, `D` delay, `C` clock, `I` network, `F` file. The object is 0 if there is none. For `S` it is the number of the task that is created, for `D` the duration in ns, and for `I` the number of the connection in the order of the calls of `socket`.
`block <letter> <object> <deadline in ns or ->` | The task waits for the object of its last call. After `W` its next call is `L` for the mutex that it released, and after `G` another `G`.
`ready <task or t>` | The task was woken by a call of that task, or by its deadline
`own <object>`, `free <object>` | The task gets or releases a mutex. After `ready` it follows at once if the task waited for a mutex.
`end <number> <reason>` | The last line. The reason is `exit`, `assert` (`SIGABRT`, which is also how Svc::FatalHandler ends a deployment), `deadlock`, `limit` (exit codes 76 and 77) or `signal`.

A task is identified by its number, an object in the executable by its offset there, and any other one except a connection by the order of first use, from 2^48. `nm -n <executable> | c++filt` shows what is at an offset: the last symbol before it. On macOS the offsets count from the address of `__mh_execute_header`, on Linux from 0. Most mutexes are members of a component instance, so the symbol is the name of the instance.

The rules of [section 2](#2-execution-model) can be checked from the trace alone, by a program that shares nothing with the simulator. The unit tests do so with `test/ut/TraceJudge.hpp`.

A trace that such a check accepts proves for this one run:

* The calls recorded came in an order that the model allows. No less urgent task acted or used processor time while a more urgent one was ready without a core, no core was idle while a task was ready, and with `SIM_MODE=fifo` equals kept their line.
* Every task received exactly the recorded charge before each step ended, and no charge exceeded the limit.
* Every wake-up had a call or a deadline as its cause, time skipped nothing, and the trace is complete.

A failure in such a run is therefore not an artifact of a broken schedule. The trace does not prove:

* That the simulator recorded what it did. The trace is its own account of the run.
* That a target or a host with real-time priorities would produce this schedule. The charges are assumed, and so is the longest one. A run also has nothing beside the tasks: no interrupt handlers, no other processes, and no limit such as `sched_rt_runtime_us` on Linux.
* That the calls did what their Os interface promises. The trace shows neither the count of a semaphore nor the contents of files, clocks and connections. The common tests of the Os services cover this.
* That the network behaves as in the host model
* Anything about other schedules, or about what happens within the code between two calls

### 6.2 Finding the Cause of a Failure

A failure is repeated with the same settings and the same executable. With another executable the same seed may give another run. This holds even for the same sources in another directory or with another version string, because both appear in events and their length can shift the downlink. `tools/locate.py` finds the choice of the seed that provoked the failure. It takes the settings and the command of the failing run:

```bash
SIM_SCRIPT=../cut.script SIM_SEED=922 SIM_CORES=2 <library>/fprime-simulated-os/Os/Simulated/tools/locate.py ./MyDeployment -a 127.0.0.1 -p 50000
```

The script repeats the run with `SIM_UNTIL`, which stops making random choices after a given call, and bisects the calls for one whose choice decides how the run ends. It prints the events that lead to this call, and the events of the run without that choice. The first difference between the two shows what provoked the failure, often a long charge that kept one task from continuing. A failure may need several such choices; the script shows one of them.

## 7. Limits

A run without a failure says nothing about the following:

* Data races and the order of memory accesses between two calls, because this code is not interrupted. Use the thread sanitizer for these. Errors that need another task between two atomic operations, as in a queue without locks, are found by neither.
* Loops that wait without a call, for example for an atomic flag. They never end, because no other task runs meanwhile. `tools/seeds.sh` stops such a run after `LIMIT` seconds of processor time.
* Host functions that are not in the table of [section 4](#4-host-model). `sleep`, `usleep`, `nanosleep`, `poll` and `select` wait in real time, in which virtual time stands still.
* Interrupts, caches, buses and the execution times of the target. Charges are not measurements: they cover what could happen, not what is likely. If a failure needs a long charge for a few instructions, look in the trace whether the task lost its core. If it did not, a more urgent task is not what delays it there. On a target it takes an interrupt, a page fault, a virtual processor that the host has stopped, or a task without real-time priority whose time slice ends.
* Spurious wake-ups, and tasks that take a mutex before a waiter to which it was released. Some hosts allow both. The condition variable of glibc can also wake a less urgent waiter first, if it waited before an earlier notification.
* CPU affinity. Every task may use every core.
* Under `uniform` and `fixed` everything that is triggered at one moment also ends at that moment. Except with `SIM_MODE=shared`, events of the ground station can therefore not fall in between.

A stack overflow ends the process by a signal, without the summary line and without the last line of the trace. The stack of a task that ended is not freed, so a deployment that starts tasks again and again needs more and more memory.

### 7.1 Inputs of a Run

A run can be repeated only if nothing else influences it. Of the inputs that the host usually provides, these are replaced: clocks, `rand` and `random`, the order of directory entries, free space, processor load and memory use. Addresses do not enter the trace or any decision of the simulator. The following stay open:

* The contents of the files and directories that the deployment reads
* `std::chrono` on macOS, which reads the clock inside the C++ library. Svc::ChronoTime therefore shows the time of the host there, and `output` differs from run to run. `trace` stays the same unless the deployment makes a decision by this time.
* `getpid`, `getrandom`, `arc4random`, `std::random_device`, `/dev/urandom` and code that decides by the value of an address. No component of F´ uses these.
* Input from the console, serial ports and any other device

If two runs with the same settings print different values of `trace`, the deployment depends on one of these.

## 8. Unit Tests

`SimulatedKernelTest`, `SimulatedHostTest` and `SimulatedRawTimeTest` are part of the unit test build of a project that lists the library, the first of them only without `FPRIME_USE_SIMULATED_OS`. `-DFPRIME_ENABLE_FPRIME_SIMULATED_OS_UTS=OFF` leaves them out. The common tests of the other services need several simulated services at once. With `FPRIME_USE_SIMULATED_OS` in a unit test build the existing executables of F´ run them on this implementation. `ci/test.sh` does both. Their random tests then repeat the same sequence until `SIM_SEED` changes.

Service | Executable | Tests that do not apply
------- | ---------- | -----------------------
Mutex | `PosixMutexTest` | None
ConditionVariable | `SimulatedConditionTest` | `PosixCondition.DifferentMutexRejected` in `PosixConditionTests` notifies from a `std::thread`
CountingSemaphore | `PosixCountingSemaphoreTest` on Linux, `DarwinCountingSemaphoreTest` on macOS | None
Queue | `PriorityQueueTest` | None
Task | `PosixTaskTest`, with `SIM_MODE=shared` | The scheduling policy of the host is not used
RawTime | `SimulatedRawTimeTest` | `PosixRawTimeTest` compares with the clock of the host, and the host model has no invalid clocks
File, FileSystem, Directory | `PosixFileTest`, `PosixFileSystemTest`, `PosixDirectoryTest` | None
Cpu, Memory | None | All, because the stubs report no values

The tasks of `PosixTaskTest` wait in loops without a delay. In the default mode this test does not end: two such tasks occupy both cores, and SCHED_FIFO never takes a core from a task for another one of the same priority. A real-time system with two cores would do the same.

## 9. Related Work

Exploring the schedules of a program is not new: CHESS enumerates them, and probabilistic concurrency testing, Shuttle and Hermit draw them from a seed. FoundationDB tests its database in a simulation with virtual time and faults. The restriction to schedules that priorities allow is not new either. The model checker Spin has it for models ([Florian, Gamble, Holzmann: Logic Model Checking of Time-Periodic Real-Time Systems, 2012](http://spinroot.com/gerard/pdf/mf_eg_gh_aiaa_2012.pdf)), and Java PathFinder for real-time Java ([Lindstrom, Mehlitz, Visser: Model Checking Real Time Java Using Java PathFinder, 2005](https://ntrs.nasa.gov/api/citations/20060014983/downloads/20060014983.pdf)). For F´, [fprime-wsts](https://github.com/vincewoo/fprime-wsts) runs deployments against simulated hardware, with faults, scenarios and recordings. It has what this library lacks: devices, plants and links between several computers. It runs on Linux. In its stepped time, which it calls experimental, two runs give the same recording. The tasks then run one at a time in the order of their queues, so it does not vary the order of tasks. [Metwally and Somov, 2025](https://doi.org/10.1109/access.2025.3606362) translate F´ components by hand into BIP models with priority rules and look for races in the models.

Two tools run unmodified programs on Linux and can repeat a run: Hermit, with `--chaos` and a seed for the schedule, on x86-64, and rr, which records a run with a random schedule (`--chaos`) and replays it. They need no library and reach code that uses the host directly. They were not tried with F´ for this document.

This library applies the idea of exploration to the compiled C++ code of a whole F´ deployment on any number of cores, and writes a trace from which a separate program can check that the schedule was allowed. It samples schedules. It does not enumerate them, so unlike a model checker it can never show that a failure is impossible.
