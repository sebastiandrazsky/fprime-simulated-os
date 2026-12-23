// ======================================================================
// \title fprime-simulated-os/Os/Simulated/test/ut/KernelTests.cpp
// \brief known answers for the execution model of the simulated operating system
//
// A process holds one simulation, so every run is made in a child process and judged by its exit code, its messages and
// its trace. TraceJudge.hpp checks every trace against the rules of the model.
// ======================================================================
#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "fprime-simulated-os/Os/Simulated/Kernel.hpp"
#include "fprime-simulated-os/Os/Simulated/test/ut/TraceJudge.hpp"

namespace {

using namespace Os::Simulated;
using Kernel::Call;
using Kernel::Nanos;
using Kernel::Op;

constexpr U64 SEEDS = 40;
constexpr U64 NONE = 0;
constexpr Nanos MILLISECOND = 1000000;
constexpr U32 LOW = 10;
constexpr U32 MIDDLE = 15;
constexpr U32 HIGH = 20;
constexpr int INVERTED = 1;  //!< Exit code of a run in which a task saw what must not happen

struct Outcome {
    int code;
    std::string messages;
    std::string trace;

    //! Value of a field of the final line
    std::string field(const std::string& name) const {
        const size_t start = this->messages.find(" " + name + "=", this->messages.find("SIM seed=")) + name.size() + 2;
        return this->messages.substr(start, this->messages.find(' ', start) - start);
    }

    //! First and last line of the trace
    std::string header() const { return this->trace.substr(0, this->trace.find('\n')); }
    std::string ending() const { return this->trace.substr(this->trace.rfind('\n', this->trace.size() - 2) + 1); }
};

std::string readAndRemove(const std::string& path) {
    std::ostringstream text;
    text << std::ifstream(path).rdbuf();
    (void)::unlink(path.c_str());
    return text.str();
}

using Settings = std::map<std::string, std::string>;

void apply(const Settings& settings) {
    for (const auto& setting : settings) {
        (void)::setenv(setting.first.c_str(), setting.second.c_str(), 1);
    }
}

//! Run a program as the main task of a simulation
Outcome simulate(void (*program)(), U64 seed, Settings settings, bool traced = true) {
    const std::string name = "KernelTests-" + std::to_string(::getpid());
    const pid_t child = ::fork();
    if (child == 0) {
        settings["SIM_SEED"] = std::to_string(seed);
        if (traced) {
            settings["SIM_TRACE"] = name + ".trace";
        }
        apply(settings);
        (void)::freopen((name + ".err").c_str(), "w", stderr);
        program();
        Kernel::finish(0, "done");
    }
    int status = 0;
    EXPECT_EQ(::waitpid(child, &status, 0), child);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : (128 + WTERMSIG(status));
    const Outcome outcome = {code, readAndRemove(name + ".err"), readAndRemove(name + ".trace")};
    if (traced && (code != Kernel::USAGE)) {
        EXPECT_EQ(TraceJudge(outcome.trace).verdict(), "") << "seed " << seed << "\n" << outcome.messages;
    }
    return outcome;
}

//! First seed whose run ends with an exit code, or NONE. Runs before it must end without an error.
U64 firstSeed(int code, void (*program)(), const Settings& settings) {
    for (U64 seed = 1; seed <= SEEDS; seed++) {
        const Outcome run = simulate(program, seed, settings);
        if (run.code == code) {
            return seed;
        }
        EXPECT_EQ(run.code, 0) << "seed " << seed << "\n" << run.messages;
    }
    return NONE;
}

struct Start {
    Kernel::Entry entry;
    U32 priority;
};

void together(const std::vector<Start>& starts) {
    std::vector<Kernel::Task*> tasks(starts.size(), nullptr);
    for (size_t i = 0; i < starts.size(); i++) {
        Kernel::spawn(tasks[i], ("task" + std::to_string(i + 1)).c_str(), starts[i].priority, starts[i].entry, nullptr,
                      0);
    }
    for (Kernel::Task* task : tasks) {
        Kernel::join(*task);
    }
}

void sleepUntil(Nanos time) {
    if (Kernel::now() < time) {
        Kernel::delay(time - Kernel::now());
    }
}

//! Wait for a common time, because on one core a task that started first could finish before the next one starts
void startTogether() {
    sleepUntil(10 * MILLISECOND);
}

//! Use processor time
void compute(int calls = 1) {
    for (; calls > 0; calls--) {
        const Call call(Op::CLOCK, nullptr);
    }
}

// ----------------------------------------------------------------------
// Programs
// ----------------------------------------------------------------------

bool s_urgent = false;

void urgentWork(void*) {
    for (int i = 0; i < 20; i++) {
        Kernel::delay(MILLISECOND);
        s_urgent = true;
        compute(2);
        s_urgent = false;
    }
}

void backgroundWork(void*) {
    startTogether();
    while (Kernel::now() < 25 * MILLISECOND) {
        compute();
        if (s_urgent) {
            Kernel::finish(INVERTED, "background work during urgent work");
        }
    }
}

//! A background task calculates while an urgent one works periodically
void preemption() {
    together({{&backgroundWork, LOW}, {&urgentWork, HIGH}});
}

void periodic() {
    together({{&urgentWork, LOW}, {&urgentWork, HIGH}});
}

bool s_pausing = false;

//! The effect of a call and the statement after it, seen by a task that makes many calls in between
void pauseAfterAnEffect() {
    together({{[](void*) {
                   startTogether();
                   for (int i = 0; i < 50; i++) {
                       {
                           const Call call(Op::CLOCK, nullptr);
                           s_pausing = true;
                       }
                       s_pausing = false;
                       compute();
                   }
               },
               LOW},
              {[](void*) {
                   startTogether();
                   for (int calls = 0; Kernel::now() < 15 * MILLISECOND;) {
                       compute();
                       calls = s_pausing ? (calls + 1) : 0;
                       if (calls == 10) {
                           Kernel::finish(INVERTED, "ten calls between an effect and the next statement");
                       }
                   }
               },
               LOW}});
}

Kernel::Lock s_first;
Kernel::Lock s_second;
Kernel::Object s_condition;
bool s_flag = false;

// Two ways to exclude other tasks: only the mutex knows its owner and can hand it the priority of those who wait
bool s_taken = false;

void enterPlain() {
    for (;;) {
        Call call(Op::TAKE, &s_condition);
        if (!s_taken) {
            s_taken = true;
            return;
        }
        call.block();
    }
}

void leavePlain() {
    Call call(Op::POST, &s_condition);
    s_taken = false;
    (void)call.wake(s_condition, false);
}

void enterMutex() {
    (void)Kernel::lock(s_first);
}

void leaveMutex() {
    (void)Kernel::unlock(s_first);
}

bool s_waiting = false;

template <void enter(), void leave()>
void ownerWork(void*) {
    startTogether();
    enter();
    compute(100);
    leave();
}

template <void enter(), void leave()>
void urgentUser(void*) {
    sleepUntil(10 * MILLISECOND + MILLISECOND / 2);
    s_waiting = true;
    enter();
    s_waiting = false;
    leave();
}

//! Neither owns nor needs what the others share
void unrelatedWork(void*) {
    sleepUntil(10 * MILLISECOND + MILLISECOND / 2);
    for (int i = 0; i < 200; i++) {
        compute();
        if (s_waiting) {
            Kernel::finish(INVERTED, "unrelated work while an urgent task waits for a less urgent one");
        }
    }
}

void inversionWithoutInheritance() {
    together({{&ownerWork<&enterPlain, &leavePlain>, LOW},
              {&unrelatedWork, MIDDLE},
              {&urgentUser<&enterPlain, &leavePlain>, HIGH}});
}

void inversionWithInheritance() {
    together({{&ownerWork<&enterMutex, &leaveMutex>, LOW},
              {&unrelatedWork, MIDDLE},
              {&urgentUser<&enterMutex, &leaveMutex>, HIGH}});
}

//! The urgent task waits for a task that waits for the owner
void inversionThroughAChain() {
    together({{&ownerWork<&enterMutex, &leaveMutex>, LOW},
              {[](void*) {
                   sleepUntil(10 * MILLISECOND + MILLISECOND / 5);
                   (void)Kernel::lock(s_second);
                   enterMutex();
                   leaveMutex();
                   (void)Kernel::unlock(s_second);
               },
               LOW + 1},
              {&unrelatedWork, MIDDLE},
              {[](void*) {
                   sleepUntil(10 * MILLISECOND + MILLISECOND / 2);
                   s_waiting = true;
                   (void)Kernel::lock(s_second);
                   s_waiting = false;
                   (void)Kernel::unlock(s_second);
               },
               HIGH}});
}

//! One task needs a moment, during which the other makes hundreds of calls
void starvation() {
    together({{[](void*) {
                   startTogether();
                   compute();
                   s_flag = true;
               },
               LOW},
              {[](void*) {
                   startTogether();
                   compute(300);
                   if (!s_flag) {
                       Kernel::finish(INVERTED, "a ready task made no call during 300 of an equal one");
                   }
               },
               LOW}});
}

//! Two equal tasks that never wait
void competition() {
    const Kernel::Entry work = [](void*) {
        startTogether();
        compute(400);
    };
    together({{work, LOW}, {work, LOW}});
}

void forward(void*) {
    startTogether();
    (void)Kernel::lock(s_first);
    (void)Kernel::lock(s_second);
    (void)Kernel::unlock(s_second);
    (void)Kernel::unlock(s_first);
}

void backward(void*) {
    startTogether();
    (void)Kernel::lock(s_second);
    (void)Kernel::lock(s_first);
    (void)Kernel::unlock(s_first);
    (void)Kernel::unlock(s_second);
}

void lockOrderInversion() {
    together({{&forward, LOW}, {&backward, LOW}});
}

void sameLockOrder() {
    together({{&forward, LOW}, {&forward, HIGH}});
}

void setter(void*) {
    startTogether();
    (void)Kernel::lock(s_first);
    s_flag = true;
    (void)Kernel::unlock(s_first);
    Kernel::notify(s_condition, false);
}

void hastyWaiter(void*) {
    startTogether();
    compute();
    if (!s_flag) {  // the notification may come between this check and the wait
        (void)Kernel::lock(s_first);
        (void)Kernel::wait(s_condition, s_first);
        (void)Kernel::unlock(s_first);
    }
}

void lostWakeUp() {
    together({{&hastyWaiter, LOW}, {&setter, LOW}});
}

//! Wait for the flag to have a value and invert it, many times
void takeTurns(bool turn) {
    startTogether();
    for (int i = 0; i < 20; i++) {
        (void)Kernel::lock(s_first);
        while (s_flag != turn) {
            (void)Kernel::wait(s_condition, s_first);
        }
        s_flag = !turn;
        if (turn) {  // one of the tasks notifies with the mutex, the other without
            Kernel::notify(s_condition, true);
        }
        (void)Kernel::unlock(s_first);
        if (!turn) {
            Kernel::notify(s_condition, false);
        }
    }
}

//! Each task sets errno in the effect of a call and expects it unchanged afterwards
void setErrorNumbers() {
    const Kernel::Entry entry = [](void* argument) {
        const int number = (argument == nullptr) ? EPIPE : EBADF;
        if (errno != 0) {
            Kernel::finish(INVERTED, "a task starts with the errno of another one");
        }
        for (int i = 0; i < 20; i++) {
            {
                const Call call(Op::CLOCK, nullptr);
                errno = number;
            }
            if (errno != number) {
                Kernel::finish(INVERTED, "errno was changed by another task");
            }
        }
    };
    static int other = 0;
    Kernel::Task* tasks[2] = {};
    Kernel::spawn(tasks[0], "pipe", LOW, entry, nullptr, 0);
    Kernel::spawn(tasks[1], "file", LOW, entry, &other, 0);
    Kernel::join(*tasks[0]);
    Kernel::join(*tasks[1]);
}

void correctWakeUps() {
    together({{[](void*) { takeTurns(false); }, LOW}, {[](void*) { takeTurns(true); }, LOW}});
}

void sleeper(void*) {
    for (Nanos time = 1; time <= 1000000000; time *= 10) {
        Kernel::delay(time);
    }
}

U32 s_units = 0;

void post() {
    Call call(Op::POST, &s_condition);
    s_units++;
    (void)call.wake(s_condition, false);
}

//! \return whether there was a unit within the time
bool waitFor(Nanos duration) {
    Nanos deadline = NONE;
    for (;;) {
        Call call(Op::TAKE, &s_condition);
        if (deadline == NONE) {
            deadline = (duration == Kernel::FOREVER) ? Kernel::FOREVER : (Kernel::now() + duration);
        }
        if (s_units > 0) {
            s_units--;
            return true;
        }
        if (Kernel::now() >= deadline) {
            return false;
        }
        call.block(deadline);
    }
}

//! Two tasks with the same deadlines, a wait that ends at its deadline and one that ends before
void timers() {
    together({{&sleeper, LOW}, {&sleeper, HIGH}});
    if (waitFor(5)) {
        Kernel::finish(INVERTED, "timed out wait was reported as woken");
    }
    Kernel::Task* task = nullptr;
    Kernel::spawn(
        task, "waker", HIGH,
        [](void*) {
            Kernel::delay(Kernel::SECOND);
            post();
        },
        nullptr, 0);
    if (!waitFor(2 * Kernel::SECOND)) {
        Kernel::finish(INVERTED, "woken wait was reported as timed out");
    }
}

U32 s_served = 0;

void served(void*) {
    (void)waitFor(Kernel::FOREVER);
    if (Kernel::priority() != ((s_served++ == 0) ? HIGH : LOW)) {
        Kernel::finish(INVERTED, "less urgent task woken first");
    }
}

void wakeOne() {
    Kernel::Task* tasks[2] = {nullptr, nullptr};
    Kernel::spawn(tasks[0], "low", LOW, &served, nullptr, 0);
    Kernel::spawn(tasks[1], "high", HIGH, &served, nullptr, 0);
    Kernel::delay(Kernel::SECOND);
    post();
    post();
    Kernel::join(*tasks[0]);
}

U32 s_turns = 0;

//! Equal tasks that only give up their core by waiting, and an urgent one that interrupts them
void line() {
    const Kernel::Entry work = [](void*) {
        startTogether();
        for (int i = 0; i < 20; i++) {
            const U32 turn = ++s_turns;
            compute(5);
            if (s_turns != turn) {
                Kernel::finish(INVERTED, "a task lost its core to an equal one");
            }
            Kernel::delay(MILLISECOND / 10);
        }
    };
    together({{work, LOW}, {work, LOW}, {work, LOW}, {&urgentWork, HIGH}});
}

//! An urgent task hands a unit to a sleeping one and takes it back before that one can run
void overtake() {
    together({{[](void*) {
                   (void)waitFor(Kernel::FOREVER);
                   Kernel::finish(INVERTED, "the woken task was first");
               },
               LOW},
              {[](void*) {
                   startTogether();
                   post();
                   (void)waitFor(1);
                   Kernel::finish(0, "the urgent task was first");
               },
               HIGH}});
}

//! The same with a mutex and a condition variable
void overtakeMutex() {
    together({{[](void*) {
                   (void)Kernel::lock(s_first);
                   (void)Kernel::wait(s_condition, s_first);
                   Kernel::finish(INVERTED, "the woken task was first");
               },
               LOW},
              {[](void*) {
                   startTogether();
                   Kernel::notify(s_condition, false);
                   (void)Kernel::lock(s_first);
                   Kernel::finish(0, "the urgent task was first");
               },
               HIGH}});
}

void spin() {
    for (;;) {
        compute();
    }
}

void limited() {
    Kernel::expire(Kernel::SECOND);
    spin();
}

void foreignThread() {
    compute();
    std::thread([] { compute(); }).join();
}

//! The world outside the processor in runs that ask for it: something happens every millisecond
void ticks(void*) {
    for (Nanos tick = 1; tick <= 20; tick++) {
        sleepUntil(tick * MILLISECOND);
    }
}

const Settings FIFO_1 = {{"SIM_MODE", "fifo"}, {"SIM_CORES", "1"}, {"SIM_CHARGE_US", "1000"}};
const Settings FIFO_2 = {{"SIM_MODE", "fifo"}, {"SIM_CORES", "2"}, {"SIM_CHARGE_US", "1000"}};
const Settings PRIORITY_1 = {{"SIM_MODE", "priority"}, {"SIM_CORES", "1"}, {"SIM_CHARGE_US", "1000"}};
const Settings PRIORITY_2 = {{"SIM_MODE", "priority"}, {"SIM_CORES", "2"}, {"SIM_CHARGE_US", "1000"}};
const Settings SHARED_1 = {{"SIM_MODE", "shared"}, {"SIM_CORES", "1"}, {"SIM_CHARGE_US", "1000"}};
const Settings PCT_1 = {{"SIM_MODE", "shared"},
                        {"SIM_POLICY", "pct"},
                        {"SIM_CORES", "1"},
                        {"SIM_CHARGE_US", "1000"},
                        {"SIM_PCT_STEPS", "800"}};
const Settings UNIFORM = {{"SIM_MODE", "shared"}, {"SIM_POLICY", "uniform"}};

Settings with(Settings settings, const std::string& name, const std::string& value) {
    settings[name] = value;
    return settings;
}

// ----------------------------------------------------------------------
// Tests
// ----------------------------------------------------------------------

TEST(Model, UrgentTaskIsNeverHeldUpOnOneCore) {
    EXPECT_EQ(firstSeed(INVERTED, &preemption, PRIORITY_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &preemption, FIFO_1), NONE);
}

TEST(Model, EqualTasksKeepTheirOrderInFifoMode) {
    EXPECT_EQ(firstSeed(INVERTED, &line, FIFO_1), NONE);
    EXPECT_NE(firstSeed(INVERTED, &line, PRIORITY_1), NONE);
    EXPECT_NE(firstSeed(INVERTED, &line, FIFO_2), NONE);  // where two of them run at the same time
}

TEST(Model, RunningTaskOvertakesAWokenOne) {
    for (const Settings& settings : {FIFO_1, PRIORITY_1}) {
        EXPECT_EQ(firstSeed(INVERTED, &overtake, settings), NONE);
        EXPECT_EQ(firstSeed(INVERTED, &overtakeMutex, settings), NONE);
    }
    EXPECT_NE(firstSeed(INVERTED, &overtake, FIFO_2), NONE);
    EXPECT_NE(firstSeed(INVERTED, &overtakeMutex, FIFO_2), NONE);
}

TEST(Model, OtherTasksRunBesideAnUrgentTaskOnTwoCores) {
    EXPECT_NE(firstSeed(INVERTED, &preemption, PRIORITY_2), NONE);
}

TEST(Model, PrioritiesDoNotMatterInSharedMode) {
    EXPECT_NE(firstSeed(INVERTED, &preemption, SHARED_1), NONE);
}

// On one core a random choice at every step hardly ever holds a task up for ten calls of another one, but ranks do
TEST(Model, TaskCanPauseBetweenAnEffectAndTheNextStatement) {
    for (const Settings& settings : {PRIORITY_2, with(SHARED_1, "SIM_CORES", "2"), PCT_1}) {
        EXPECT_NE(firstSeed(INVERTED, &pauseAfterAnEffect, settings), NONE);
    }
}

TEST(Model, InheritanceBoundsAnInversion) {
    EXPECT_NE(firstSeed(INVERTED, &inversionWithoutInheritance, PRIORITY_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &inversionWithInheritance, PRIORITY_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &inversionThroughAChain, PRIORITY_1), NONE);
    EXPECT_NE(firstSeed(INVERTED, &inversionWithoutInheritance, FIFO_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &inversionWithInheritance, FIFO_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &inversionThroughAChain, FIFO_1), NONE);
}

TEST(Model, TimersAreExact) {
    for (const Settings& settings : {FIFO_1, FIFO_2, PRIORITY_1, PRIORITY_2, SHARED_1}) {
        EXPECT_EQ(firstSeed(INVERTED, &timers, settings), NONE);
    }
}

TEST(Model, ErrorNumberBelongsToTheTask) {
    for (const char* backend : {"fiber", "thread"}) {
        for (U64 seed = 1; seed <= SEEDS / 10; seed++) {
            EXPECT_EQ(simulate(&setErrorNumbers, seed, with(SHARED_1, "SIM_BACKEND", backend)).code, 0);
        }
    }
}

TEST(Model, MostUrgentWaiterIsWokenFirst) {
    EXPECT_EQ(firstSeed(INVERTED, &wakeOne, FIFO_1), NONE);
    EXPECT_EQ(firstSeed(INVERTED, &wakeOne, PRIORITY_1), NONE);
    EXPECT_NE(firstSeed(INVERTED, &wakeOne, SHARED_1), NONE);
}

// The judge knows that a core N is reserved for the ground station and that its steps are not charged
TEST(Model, EnvironmentActsOnTimeAndBesideTheCoresInSharedMode) {
    for (const Settings& settings : {PRIORITY_1, PRIORITY_2, SHARED_1}) {
        const bool shared = settings.at("SIM_MODE") == "shared";
        const std::string trace = simulate(&periodic, 1, with(settings, "TEST_TICKS", "1")).trace;
        EXPECT_EQ(trace.find("\n1 0 0 new 0 main\n2 0 1 new 256 ground\n3 0 1 charge 0\n"), trace.find('\n'));
        U64 count = 0;
        std::istringstream lines(trace);
        for (std::string line; std::getline(lines, line);) {
            U64 sequence = 0;
            Nanos time = 0;
            U32 task = 0;
            char event[16] = "";
            char value[16] = "";
            (void)std::sscanf(line.c_str(), "%" SCNu64 " %" SCNu64 " %" SCNu32 " %15s %15s", &sequence, &time, &task,
                              event, value);
            if ((task == 1) && (std::strcmp(event, "on") == 0)) {
                EXPECT_EQ(std::strcmp(value, settings.at("SIM_CORES").c_str()) == 0, shared) << line;
                EXPECT_EQ(time, count * MILLISECOND);
                count++;
            }
        }
        EXPECT_EQ(count, 21);
    }
}

TEST(Policy, PctKeepsATaskWaiting) {
    EXPECT_EQ(firstSeed(INVERTED, &starvation, SHARED_1), NONE);
    EXPECT_NE(firstSeed(INVERTED, &starvation, PCT_1), NONE);
}

// Once both tasks run they change places when the first one is done, and otherwise only where their ranks change
TEST(Policy, PctChangesRanksLessThanDTimes) {
    size_t most = 0;
    for (const char* depth : {"1", "3"}) {
        for (U64 seed = 1; seed <= SEEDS; seed++) {
            std::istringstream lines(simulate(&competition, seed, with(PCT_1, "SIM_PCT", depth)).trace);
            std::string turns;
            for (std::string line; std::getline(lines, line);) {
                const size_t call = line.find(" op C");
                if ((call != std::string::npos) && (turns.empty() || (turns.back() != line[call - 1]))) {
                    turns += line[call - 1];
                }
            }
            ASSERT_GE(turns.size(), 2) << "seed " << seed;
            const size_t changes = turns.size() - 2;  // without the start of the second task
            ASSERT_LE(changes, std::strtoul(depth, nullptr, 10)) << "seed " << seed << ": " << turns;
            most = std::max(most, changes);
        }
    }
    EXPECT_EQ(most, 3);
}

TEST(Defects, LockOrderInversionIsFound) {
    for (const Settings& settings : {PRIORITY_1, PRIORITY_2, SHARED_1, with(PCT_1, "SIM_PCT_STEPS", "20")}) {
        EXPECT_NE(firstSeed(Kernel::DEADLOCK, &lockOrderInversion, settings), NONE);
    }
}

TEST(Defects, LostWakeUpIsFound) {
    for (const Settings& settings : {PRIORITY_1, PRIORITY_2, SHARED_1, with(PCT_1, "SIM_PCT_STEPS", "20")}) {
        EXPECT_NE(firstSeed(Kernel::DEADLOCK, &lostWakeUp, settings), NONE);
    }
}

TEST(Defects, CorrectProgramsRaiseNothing) {
    for (const Settings& settings : {FIFO_1, FIFO_2, PRIORITY_1, PRIORITY_2, SHARED_1, PCT_1, UNIFORM}) {
        EXPECT_EQ(firstSeed(Kernel::DEADLOCK, &correctWakeUps, settings), NONE);
        EXPECT_EQ(firstSeed(Kernel::DEADLOCK, &sameLockOrder, settings), NONE);
    }
}

TEST(Defects, ReportNamesTimeTaskCallAndWaits) {
    const U64 seed = firstSeed(Kernel::DEADLOCK, &lockOrderInversion, SHARED_1);
    const Outcome run = simulate(&lockOrderInversion, seed, SHARED_1);
    ASSERT_EQ(run.code, Kernel::DEADLOCK);
    std::istringstream ending(run.ending());
    std::string sequence;
    std::string time;
    std::string task;
    ending >> sequence >> time >> task;
    for (const std::string& expected :
         {"SIM AT point=" + run.field("points") + " time=" + time + " task=" + task + " name=task" + task + " last=L",
          std::string("own and wait for mutexes in a cycle"), std::string("main (task 0) waits in J for task task1"),
          std::string("task1 (task 1) waits in L for object"), std::string("task2 (task 2) waits in L for object"),
          std::string("owned by task1"), std::string("owned by task2")}) {
        EXPECT_NE(run.messages.find(expected), std::string::npos) << expected << "\n" << run.messages;
    }
}

TEST(Trace, HeaderNamesTheModel) {
    EXPECT_EQ(simulate(&periodic, 7, SHARED_1).header(), "H 3 1 1000000 shared legal 100 0 0 7");
    EXPECT_EQ(simulate(&periodic, 7, PCT_1).header(), "H 3 1 1000000 shared pct 100 3 800 7");
    EXPECT_EQ(simulate(&periodic, 7, UNIFORM).header(), "H 3 2 0 shared uniform 0 0 0 7");
}

TEST(Trace, LastLineNamesTheEnd) {
    struct Program {
        void (*run)();
        int code;
        const char* reason;
    };
    const std::vector<Program> programs = {{&periodic, 0, "exit"},
                                           {[] { (void)waitFor(Kernel::FOREVER); }, Kernel::DEADLOCK, "deadlock"},
                                           {&limited, Kernel::TIME_LIMIT, "limit"},
                                           {[] {
                                                compute();
                                                ::abort();
                                            },
                                            128 + SIGABRT, "assert"},
                                           {[] {
                                                compute();
                                                (void)::raise(SIGTRAP);
                                            },
                                            128 + SIGTRAP, "signal"}};
    for (const Program& program : programs) {
        const Outcome run = simulate(program.run, 1, SHARED_1);
        EXPECT_EQ(run.code, program.code);
        std::istringstream ending(run.ending());
        std::vector<std::string> fields;
        for (std::string field; ending >> field;) {
            fields.push_back(field);
        }
        ASSERT_EQ(fields.size(), 6) << run.ending();
        EXPECT_EQ(fields[3], "end");
        EXPECT_EQ(fields[4], fields[0]);
        EXPECT_EQ(fields[5], program.reason);
    }
}

TEST(Replay, SeedDeterminesTheTrace) {
    for (void (*program)() : {&preemption, &lockOrderInversion, &lostWakeUp}) {
        for (Settings settings : {FIFO_2, PRIORITY_1, PRIORITY_2, SHARED_1, PCT_1}) {
            for (U64 seed = 1; seed <= 5; seed++) {
                const Outcome run = simulate(program, seed, settings);
                EXPECT_EQ(run.field("trace"), simulate(program, seed, settings, false).field("trace"));
                for (const char* backend : {"fiber", "thread"}) {
                    const Outcome repeated = simulate(program, seed, with(settings, "SIM_BACKEND", backend));
                    EXPECT_EQ(run.trace, repeated.trace);
                    EXPECT_EQ(run.field("order"), repeated.field("order"));
                }
            }
        }
    }
}

TEST(Replay, SeedsDiffer) {
    EXPECT_NE(simulate(&preemption, 1, SHARED_1).field("trace"), simulate(&preemption, 2, SHARED_1).field("trace"));
}

// After the given call no further random choice is made, up to it nothing changes
TEST(Replay, ScheduleCanBeCutShort) {
    const std::string whole = simulate(&periodic, 1, SHARED_1).trace;
    const std::string cut = simulate(&periodic, 1, with(SHARED_1, "SIM_UNTIL", "50")).trace;
    size_t common = 0;
    while ((common < cut.size()) && (common < whole.size()) && (cut[common] == whole[common])) {
        common++;
    }
    U64 calls = 0;
    for (size_t at = cut.find(" op "); at < common; at = cut.find(" op ", at + 1)) {
        calls += (cut[at + 4] != static_cast<char>(Op::RESUME)) ? 1 : 0;
    }
    EXPECT_GE(calls, 50);
    EXPECT_LT(common, cut.size());
}

std::string s_executable;

struct Command {
    int status;  //!< as returned by pclose
    std::string output;
};

Command execute(const std::string& command) {
    Command result = {0, ""};
    FILE* const tool = ::popen((command + " 2>&1").c_str(), "r");
    for (char text[200] = ""; std::fgets(text, sizeof(text), tool) != nullptr;) {
        result.output += text;
    }
    result.status = ::pclose(tool);
    return result;
}

// The call that locate.py names decides how the run ends: with its choice the run fails, without it does not
TEST(Tools, LocateFindsTheDecidingCall) {
    const U64 seed = firstSeed(Kernel::DEADLOCK, &lostWakeUp, SHARED_1);
    ASSERT_NE(seed, NONE);
    const std::string locate = " python3 \"" SIMULATED_TOOLS "/locate.py\" ";
    const Command search = execute("SIM_MODE=shared SIM_CORES=1 SIM_CHARGE_US=1000 SIM_SEED=" + std::to_string(seed) +
                                   locate + "\"" + s_executable + "\" lost-wake-up");
    const std::string& output = search.output;
    ASSERT_EQ(search.status, 0) << output;
    const std::string answer = "The choice at call ";
    const size_t at = output.find(answer);
    ASSERT_NE(at, std::string::npos) << output;
    const U64 call = std::strtoull(output.c_str() + at + answer.size(), nullptr, 10);
    ASSERT_GT(call, 0) << output;
    EXPECT_EQ(simulate(&lostWakeUp, seed, with(SHARED_1, "SIM_UNTIL", std::to_string(call))).code, Kernel::DEADLOCK);
    EXPECT_EQ(simulate(&lostWakeUp, seed, with(SHARED_1, "SIM_UNTIL", std::to_string(call - 1))).code, 0);
    // An ordinary executable is not started: it would wait for a real ground station
    const Command ordinary = execute(locate + "/bin/sh -c 'echo started'");
    EXPECT_NE(ordinary.status, 0);
    EXPECT_NE(ordinary.output.find("not from a build"), std::string::npos) << ordinary.output;
}

TEST(Tools, SeedsReportsFailuresAndMistakes) {
    const std::string settings = "SIM_MODE=shared SIM_CORES=1 SIM_CHARGE_US=1000 ";
    const std::string seeds = "\"" SIMULATED_TOOLS "/seeds.sh\" ";
    const std::string deployment = " \"" + s_executable + "\" ";
    const std::string first = std::to_string(firstSeed(Kernel::DEADLOCK, &lostWakeUp, SHARED_1));
    const Command failure = execute(settings + seeds + first + " " + first + deployment + "lost-wake-up");
    EXPECT_EQ(WEXITSTATUS(failure.status), 1);
    EXPECT_EQ(failure.output, "seed " + first + ": exit code 75, end=\"deadlock\" \n1 of 1 seeds\n");

    // Wrong settings end the search at once and are named
    const Command setting = execute("JOBS=1 SIM_MODE=x " + seeds + "1 1000" + deployment + "lost-wake-up");
    EXPECT_EQ(WEXITSTATUS(setting.status), 2);
    EXPECT_EQ(setting.output.find("seed 1: exit code 74, SIM error: SIM_MODE must be one of fifo priority shared\n"), 0)
        << setting.output;
    EXPECT_EQ(setting.output.find("seed 2:"), std::string::npos) << setting.output;

    // Processor time is limited, because a task that waits in a loop never ends
    const Command endless = execute("LIMIT=1 " + seeds + "1 1" + deployment + "endless");
    EXPECT_EQ(WEXITSTATUS(endless.status), 1);
    EXPECT_NE(endless.output.find("stopped after 1 s of processor time"), std::string::npos) << endless.output;

    for (const std::string& arguments : {std::string(), std::string("--help"), "3 1" + deployment, "a 1" + deployment,
                                         deployment + "1 3", std::string("1 3 missing"), std::string("1 3 /bin/sh")}) {
        const Command mistake = execute(seeds + arguments);
        EXPECT_EQ(WEXITSTATUS(mistake.status), 2) << arguments << "\n" << mistake.output;
        EXPECT_NE(mistake.output, "");
    }
}

TEST(Usage, MistakesAreRefused) {
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_CORES", "0"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_CORES", "two"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_CORES", "-1"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_CORES", "4294967297"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_CHARGE_US", "18446744073709552"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_UNTIL", "-1"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_UNTIL", "18446744073709551616"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_BACKEND", "threads"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, {{"SIM_MODE", "realtime"}}).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&limited, 1, with(PCT_1, "SIM_PCT", "0")).code, Kernel::USAGE);
    EXPECT_EQ(simulate(&foreignThread, 1, {}).code, Kernel::USAGE);
}

}  // namespace

int main(int argc, char** argv) {
    s_executable = argv[0];
    if ((argc == 2) && (std::strcmp(argv[1], "lost-wake-up") == 0)) {
        lostWakeUp();  // as a deployment, for the tools
        return 0;
    }
    if ((argc == 2) && (std::strcmp(argv[1], "endless") == 0)) {
        for (volatile bool ready = false; !ready;) {
        }
    }
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

//! The kernel asks this function for the task outside the processor
Kernel::Entry Os::Simulated::Kernel::environment() {
    return (::getenv("TEST_TICKS") != nullptr) ? &ticks : nullptr;
}
