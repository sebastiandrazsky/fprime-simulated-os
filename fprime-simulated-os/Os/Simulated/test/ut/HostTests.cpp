// ======================================================================
// \title fprime-simulated-os/Os/Simulated/test/ut/HostTests.cpp
// \brief tests for the host model and for the parts of the Os implementations that the common Os tests do not cover
//
// All tests share one simulation, in which they are the main task, and follow the script below. Started with an
// argument the executable is a deployment instead, which uses the link and a file without a pause, or misuses a socket.
// ======================================================================
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#ifdef __linux__
#include <sys/timerfd.h>
#endif
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <regex>
#include <string>
#include <vector>
#include "Os/Posix/Models/FppConstantsAc.hpp"
#include "fprime-simulated-os/Os/Simulated/Directory.hpp"
#include "fprime-simulated-os/Os/Simulated/File.hpp"
#include "fprime-simulated-os/Os/Simulated/Host.hpp"
#include "fprime-simulated-os/Os/Simulated/Kernel.hpp"
#include "fprime-simulated-os/Os/Simulated/Task.hpp"

namespace {

using namespace Os::Simulated;
using SimulatedDirectory = Directory::SimulatedDirectory;
using SimulatedFile = File::SimulatedFile;
using SimulatedTask = Task::SimulatedTask;

const char* const SCRIPT_FILE = "HostTests.script";
const char* const DEPLOYMENT_SCRIPT_FILE = "HostTests.faults";
const char* const DATA_FILE = "HostTests.data";
const char* const DATA_DIRECTORY = "HostTests.directory";
const char* const SCRIPT =
    "# microseconds, action, arguments\n"
    "1000000 up 0102\n"
    "2000000 up 010203\n"
    "3000000 drop 1000000\n"
    "5000000 cut 0\n"
    "6000000 refuse 1000000\n"
    "8000000 partial 2\n"
    "9000000 file 1\n"
    "11000000 close 0\n"
    "12000000 half 1000000\n"
    "14000000 buffer 100\n"
    "14000000 pause 3000000\n"
    "18000000 rate 100\n"
    "21000000 up 0a\n"
    "23000000 drop 0\n"
    "30000000 end\n";

void sleepUntil(U64 seconds) {
    // Half a second later than the action of the script, which may be delayed by other calls
    const Kernel::Nanos time = seconds * Kernel::SECOND + Kernel::SECOND / 2;
    ASSERT_LT(Kernel::now(), time);
    Kernel::delay(time - Kernel::now());
}

volatile sig_atomic_t s_brokenPipes = 0;

void countBrokenPipe(int) {
    s_brokenPipes = s_brokenPipes + 1;
}

int s_received = 0;
int s_error = 0;

void receive(void* descriptor) {
    U8 data[4];
    s_received = static_cast<int>(::recv(*static_cast<int*>(descriptor), data, sizeof(data), 0));
    s_error = errno;
}

int openConnection() {
    const int descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
    EXPECT_GE(descriptor, 0);
    return (::connect(descriptor, nullptr, 0) == 0) ? descriptor : -1;
}

TEST(Host, LinkFollowsTheScript) {
    U8 data[100] = {};
    sleepUntil(1);  // nobody was connected, so the first bytes are lost
    int descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    ASSERT_EQ(::recv(descriptor, data, sizeof(data), 0), 3);  // waits for the ground
    EXPECT_EQ(data[2], 3);
    EXPECT_GE(Kernel::now(), 2 * Kernel::SECOND);

    // drop: a waiting receiver notices the loss, new connections are refused for a second
    Kernel::Task* task = nullptr;
    Kernel::spawn(task, "receiver", 1, &receive, &descriptor, 0);
    sleepUntil(3);
    Kernel::join(*task);
    EXPECT_EQ(s_received, -1);
    EXPECT_EQ(s_error, ECONNRESET);
    EXPECT_EQ(::close(descriptor), 0);
    EXPECT_EQ(openConnection(), -1);
    EXPECT_EQ(errno, ECONNREFUSED);

    // cut: the next send notices the loss, and the ones after it raise a signal
    sleepUntil(4);
    descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    EXPECT_EQ(::connect(descriptor, nullptr, 0), -1);
    EXPECT_EQ(errno, EISCONN);
    EXPECT_EQ(::send(descriptor, data, sizeof(data), 0), static_cast<ssize_t>(sizeof(data)));
    sleepUntil(5);
    for (const int error : {ECONNRESET, EPIPE}) {
        EXPECT_EQ(s_brokenPipes, 0);
        EXPECT_EQ(::send(descriptor, data, sizeof(data), 0), -1);
        EXPECT_EQ(errno, error);
    }
    EXPECT_EQ(s_brokenPipes, 1);
    EXPECT_EQ(::close(descriptor), 0);

    // refuse: an existing connection stays, new ones are refused for a second
    descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    sleepUntil(6);
    EXPECT_EQ(openConnection(), -1);
    EXPECT_EQ(::send(descriptor, data, sizeof(data), 0), static_cast<ssize_t>(sizeof(data)));

    // partial: the next two transfers move only a part
    sleepUntil(8);
    for (int i = 0; i < 2; i++) {
        const ssize_t sent = ::send(descriptor, data, sizeof(data), 0);
        EXPECT_GE(sent, 1);
        EXPECT_LT(sent, static_cast<ssize_t>(sizeof(data)));
    }
    EXPECT_EQ(::send(descriptor, data, sizeof(data), 0), static_cast<ssize_t>(sizeof(data)));
    EXPECT_EQ(::shutdown(descriptor, SHUT_RDWR), 0);
    EXPECT_EQ(::recv(descriptor, data, sizeof(data), 0), 0);
    EXPECT_EQ(::close(descriptor), 0);
    EXPECT_EQ(::close(descriptor), -1);
}

//! Expect a transfer to end like this. An error is given as a negative number.
void expectTransfer(ssize_t result, ssize_t expected) {
    const int error = errno;
    EXPECT_EQ(result, std::max(expected, static_cast<ssize_t>(-1)));
    if (expected < 0) {
        EXPECT_EQ(error, -expected);
    }
}

TEST(Host, FileOperationFailsOnce) {
    const U8 data[4] = {1, 2, 3, 4};
    FwSizeType size = sizeof(data);
    SimulatedFile file;
    ASSERT_EQ(file.open(DATA_FILE, SimulatedFile::OPEN_CREATE, SimulatedFile::OVERWRITE), SimulatedFile::OP_OK);
    sleepUntil(9);
    EXPECT_EQ(file.write(data, size, SimulatedFile::WAIT), SimulatedFile::NO_SPACE);
    EXPECT_EQ(size, 0);
    size = sizeof(data);
    EXPECT_EQ(file.write(data, size, SimulatedFile::WAIT), SimulatedFile::OP_OK);
    EXPECT_EQ(size, sizeof(data));
    file.close();
    (void)::unlink(DATA_FILE);
}

TEST(Host, GroundClosesInOrder) {
    U8 data[100] = {};
    int descriptor = openConnection();
    ASSERT_GE(descriptor, 0);

    // close: the end is seen by a receiver, but a sender loses its first bytes without knowing, and then finds a broken
    // pipe, which raises a signal unless that is turned off
    expectTransfer(::recv(descriptor, data, sizeof(data), 0), 0);
    EXPECT_GE(Kernel::now(), 11 * Kernel::SECOND);
    expectTransfer(::send(descriptor, data, sizeof(data), 0), sizeof(data));
    expectTransfer(::recv(descriptor, data, sizeof(data), 0), 0);
    s_brokenPipes = 0;
    expectTransfer(::send(descriptor, data, sizeof(data), 0), -EPIPE);
    EXPECT_EQ(s_brokenPipes, 1);
#ifdef MSG_NOSIGNAL
    expectTransfer(::send(descriptor, data, sizeof(data), MSG_NOSIGNAL), -EPIPE);
#endif
#ifdef SO_NOSIGPIPE
    const int enable = 1;
    ASSERT_EQ(::setsockopt(descriptor, SOL_SOCKET, SO_NOSIGPIPE, &enable, sizeof(enable)), 0);
    expectTransfer(::send(descriptor, data, sizeof(data), 0), -EPIPE);
#endif
    EXPECT_EQ(s_brokenPipes, 1);
    EXPECT_EQ(::close(descriptor), 0);
    EXPECT_EQ(::setsockopt(descriptor, SOL_SOCKET, SO_REUSEADDR, data, sizeof(int)), -1);
    EXPECT_EQ(errno, EBADF);

    // half: the ground still reads, until it resets the connection a second later
    descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    expectTransfer(::recv(descriptor, data, sizeof(data), 0), 0);
    EXPECT_GE(Kernel::now(), 12 * Kernel::SECOND);
    expectTransfer(::send(descriptor, data, sizeof(data), 0), sizeof(data));
    sleepUntil(13);
    expectTransfer(::send(descriptor, data, sizeof(data), 0), -EPIPE);
    EXPECT_EQ(::close(descriptor), 0);
}

TEST(Host, SendWaitsForRoom) {
    const Kernel::Nanos tolerance = Kernel::SECOND / 5;  // for the charges of a few calls
    U8 data[150] = {};
    const int descriptor = openConnection();
    ASSERT_GE(descriptor, 0);

    // The ground does not read until 17 s. The buffer takes 100 bytes, more wait until the timeout, or without end.
    sleepUntil(14);
    struct timeval timeout = {1, 0};
    ASSERT_EQ(::setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)), 0);
    Kernel::Nanos start = Kernel::now();
    expectTransfer(::send(descriptor, data, sizeof(data), 0), 100);
    EXPECT_GE(Kernel::now(), start + Kernel::SECOND);
    EXPECT_LT(Kernel::now(), start + Kernel::SECOND + tolerance);
    timeout.tv_sec = 0;
    timeout.tv_usec = 100000;
    ASSERT_EQ(::setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)), 0);
    expectTransfer(::send(descriptor, data, 1, 0), -EAGAIN);
    timeout.tv_usec = 0;
    ASSERT_EQ(::setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)), 0);
    expectTransfer(::send(descriptor, data, 50, 0), 50);
    EXPECT_GE(Kernel::now(), 17 * Kernel::SECOND);
    EXPECT_LT(Kernel::now(), 17 * Kernel::SECOND + tolerance);

    // The ground reads 100 bytes a second
    sleepUntil(18);
    start = Kernel::now();
    expectTransfer(::send(descriptor, data, 100, 0), 100);
    EXPECT_LT(Kernel::now(), start + tolerance);
    expectTransfer(::send(descriptor, data, 100, 0), 100);
    EXPECT_GE(Kernel::now(), start + Kernel::SECOND);
    EXPECT_LT(Kernel::now(), start + Kernel::SECOND + tolerance);
    EXPECT_EQ(::close(descriptor), 0);
}

// Close does not wake a receiver, and the next connection is none of its business
TEST(Host, CallStaysWithItsConnection) {
    U8 data[4] = {};
    s_received = 77;
    static int descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    Kernel::Task* task = nullptr;
    Kernel::spawn(task, "receiver", 1, &receive, &descriptor, 0);
    Kernel::delay(Kernel::SECOND / 5);
    ASSERT_EQ(::close(descriptor), 0);
    ASSERT_EQ(openConnection(), descriptor);
    expectTransfer(::recv(descriptor, data, sizeof(data), 0), 1);
    EXPECT_EQ(data[0], 10);
    EXPECT_GE(Kernel::now(), 21 * Kernel::SECOND);
    EXPECT_EQ(::close(descriptor), 0);
    EXPECT_EQ(s_received, 77);
}

//! Virtual time in microseconds since the epoch
U64 microseconds() {
    return Host::EPOCH * 1000000 + Kernel::now() / 1000;
}

// A clock is read when the call takes effect, which is between its start and its return
// The bytes that were taken before a reset are reported first, the reset by the next call
TEST(Host, ResetEndsAWaitingSend) {
    U8 data[200] = {};
    sleepUntil(22);
    const int descriptor = openConnection();
    ASSERT_GE(descriptor, 0);
    const ssize_t sent = ::send(descriptor, data, sizeof(data), 0);
    EXPECT_GE(sent, 100);
    EXPECT_LT(sent, static_cast<ssize_t>(sizeof(data)));
    s_brokenPipes = 0;
    expectTransfer(::send(descriptor, data, sizeof(data), 0), -ECONNRESET);
    EXPECT_EQ(s_brokenPipes, 0);
    expectTransfer(::send(descriptor, data, sizeof(data), 0), -EPIPE);
    EXPECT_EQ(::close(descriptor), 0);
}

TEST(Host, ClocksShowVirtualTime) {
    struct timespec precise;
    struct timeval coarse;
    const U64 start = microseconds();
    ASSERT_EQ(::clock_gettime(CLOCK_REALTIME, &precise), 0);
    const U64 first = static_cast<U64>(precise.tv_sec) * 1000000 + static_cast<U64>(precise.tv_nsec) / 1000;
    EXPECT_GE(first, start);
    const U64 middle = microseconds();
    EXPECT_LE(first, middle);
    ASSERT_EQ(::gettimeofday(&coarse, nullptr), 0);
    const U64 second = static_cast<U64>(coarse.tv_sec) * 1000000 + static_cast<U64>(coarse.tv_usec);
    EXPECT_GE(second, middle);
    EXPECT_LE(second, microseconds());
    EXPECT_LT(start, microseconds());
    EXPECT_EQ(static_cast<U64>(::time(nullptr)), microseconds() / 1000000);
    const U64 third = microseconds();
    const U64 system = static_cast<U64>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
    EXPECT_GE(system, third);
    EXPECT_LE(system, microseconds());
}

TEST(Host, GeneratorsRepeatTheirSequence) {
    std::vector<long> numbers[2];
    for (std::vector<long>& sequence : numbers) {
        ::srand(5);
        ::srandom(7);
        for (int i = 0; i < 10; i++) {
            sequence.push_back(::rand());
            sequence.push_back(::random());
        }
    }
    EXPECT_EQ(numbers[0], numbers[1]);
    EXPECT_NE(numbers[0][0], numbers[0][2]);
}

TEST(Host, DirectoriesAreSorted) {
    SimulatedDirectory directory;
    ASSERT_EQ(directory.open(DATA_DIRECTORY, SimulatedDirectory::CREATE_EXCLUSIVE), SimulatedDirectory::OP_OK);
    for (const char* name : {"c", "a", "d", "b"}) {
        std::ofstream(std::string(DATA_DIRECTORY) + "/" + name) << name;
    }
    for (int i = 0; i < 2; i++) {
        std::string names;
        char name[10] = "";
        ASSERT_EQ(directory.rewind(), SimulatedDirectory::OP_OK);
        while (directory.read(name, sizeof(name)) == SimulatedDirectory::OP_OK) {
            names += name;
        }
        EXPECT_EQ(names, "abcd");
    }
    directory.close();
    for (const char* name : {"a", "b", "c", "d"}) {
        (void)::unlink((std::string(DATA_DIRECTORY) + "/" + name).c_str());
    }
    (void)::rmdir(DATA_DIRECTORY);
}

#ifdef __linux__
TEST(Host, TimerCountsItsExpirations) {
    constexpr Kernel::Nanos INTERVAL = Kernel::SECOND / 10;
    const int timer = ::timerfd_create(CLOCK_MONOTONIC, 0);
    ASSERT_GE(timer, 0);
    struct itimerspec value = {};
    value.it_value.tv_nsec = value.it_interval.tv_nsec = static_cast<long>(INTERVAL);
    const Kernel::Nanos begin = Kernel::now();
    ASSERT_EQ(::timerfd_settime(timer, 0, &value, nullptr), 0);
    const Kernel::Nanos armed = Kernel::now();

    U64 total = 0;
    for (int i = 0; i < 20; i++) {
        U64 count = 0;
        if (i == 10) {
            Kernel::delay((5 * INTERVAL) / 2);  // what expires here is counted by the next read
        }
        ASSERT_EQ(::read(timer, &count, sizeof(count)), static_cast<ssize_t>(sizeof(count)));
        EXPECT_GE(count, (i == 10) ? 2U : 1U);
        total += count;
        EXPECT_GE(Kernel::now(), begin + (total * INTERVAL));
        EXPECT_LT(Kernel::now(), armed + ((total + 1) * INTERVAL) + Kernel::SECOND);
    }
    EXPECT_EQ(::close(timer), 0);
}
#endif

TEST(Host, FreeSpaceIsConstant) {
    struct statvfs status;
    ASSERT_EQ(::statvfs(".", &status), 0);
    EXPECT_GT(status.f_bfree, 0);
    EXPECT_LT(status.f_bfree, status.f_blocks);
}

U32 s_priority = 0;

void reportPriority(void*) {
    s_priority = Kernel::priority();
}

U32 startedPriority(FwTaskPriorityType priority) {
    SimulatedTask task;
    const Os::TaskInterface::Arguments arguments(Os::TaskString("task"), &reportPriority, nullptr, priority);
    EXPECT_EQ(task.start(arguments), SimulatedTask::OP_OK);
    EXPECT_EQ(task.join(), SimulatedTask::OP_OK);
    return s_priority;
}

U32 s_inherited = 0;

void startWithDefault(void*) {
    s_inherited = startedPriority(SimulatedTask::TASK_PRIORITY_DEFAULT);
}

TEST(Task, PriorityOfTheModel) {
    EXPECT_EQ(startedPriority(34), 34);
    EXPECT_EQ(startedPriority(static_cast<FwTaskPriorityType>(Os::Posix::TASK_PRIORITY_NON_REALTIME)), 0);
    EXPECT_EQ(startedPriority(SimulatedTask::TASK_PRIORITY_DEFAULT), 0);  // of the main task
    SimulatedTask task;
    ASSERT_EQ(task.start(Os::TaskInterface::Arguments(Os::TaskString("creator"), &startWithDefault, nullptr, 21)),
              SimulatedTask::OP_OK);
    ASSERT_EQ(task.join(), SimulatedTask::OP_OK);
    EXPECT_EQ(s_inherited, 21);
}

volatile sig_atomic_t s_interrupted = 0;

void interrupt(int) {
    s_interrupted = 1;
}

TEST(Host, ScriptEndsWithAnInterrupt) {
    (void)::signal(SIGINT, &interrupt);
    sleepUntil(29);
    EXPECT_EQ(s_interrupted, 0);
    sleepUntil(30);
    EXPECT_EQ(s_interrupted, 1);
}

std::string s_executable;

//! A deployment on which every fault has an effect. The script ends it.
void useLinkAndFile() {
    const U8 data[4] = {1, 2, 3, 4};
    SimulatedFile file;
    (void)file.open(DATA_FILE, SimulatedFile::OPEN_CREATE, SimulatedFile::OVERWRITE);
    (void)std::fprintf(stderr, "number=%d \n", ::rand());
    for (int descriptor = -1;;) {
        FwSizeType size = sizeof(data);
        (void)file.write(data, size, SimulatedFile::WAIT);
        const bool connected = descriptor >= 0;
        if (!connected) {
            descriptor = ::socket(AF_INET, SOCK_STREAM, 0);
        }
        if ((!connected && (::connect(descriptor, nullptr, 0) != 0)) ||
            (::send(descriptor, data, sizeof(data), 0) < 0)) {
            (void)::close(descriptor);
            descriptor = -1;
        }
        Kernel::delay(Kernel::SECOND / 100);
    }
}

//! Uses of a socket that would do something else than on a host
void misuse(const std::string& use) {
    U8 data[4] = {};
    struct timeval timeout = {1, 0};
    const int descriptor = ::socket(AF_INET, (use == "datagram") ? SOCK_DGRAM : SOCK_STREAM, 0);
    if (use == "receive-timeout") {
        (void)::setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    } else if (use == "receive-flags") {
        (void)::recv(descriptor, data, sizeof(data), MSG_PEEK);
    } else if (use == "send-flags") {
        (void)::send(descriptor, data, sizeof(data), MSG_DONTWAIT);
    } else if (use == "half-shutdown") {
        (void)::shutdown(descriptor, SHUT_WR);
    }
}

struct Run {
    int code;
    std::map<std::string, std::string> fields;  //!< that the deployment and the simulator print
};

//! Run this executable as a deployment
Run deploy(const std::string& argument, const std::string& script, const std::string& settings = "") {
    std::ofstream(DEPLOYMENT_SCRIPT_FILE) << script;
    std::string output;
    FILE* const run = ::popen(("SIM_SCRIPT=" + std::string(DEPLOYMENT_SCRIPT_FILE) + " " + settings + " \"" +
                               s_executable + "\" " + argument + " 2>&1")
                                  .c_str(),
                              "r");
    for (char text[200] = ""; std::fgets(text, sizeof(text), run) != nullptr;) {
        output += text;
    }
    const int status = ::pclose(run);
    (void)::unlink(DEPLOYMENT_SCRIPT_FILE);
    (void)::unlink(DATA_FILE);
    Run result = {WIFEXITED(status) ? WEXITSTATUS(status) : (128 + WTERMSIG(status)), {}};
    const std::regex field("(\\w+)=(\\S+)");
    for (std::sregex_iterator match(output.begin(), output.end(), field); match != std::sregex_iterator(); ++match) {
        result.fields[(*match)[1]] = (*match)[2];
    }
    return result;
}

std::map<std::string, std::string> runWithFaults(const std::string& settings) {
    const Run run = deploy("faults", "1000000 random 10000000 10\n30000000 end\n", settings);
    EXPECT_EQ(run.code, 0);
    return run.fields;
}

TEST(Host, RandomFaultsDependOnTheSeedOnly) {
    std::map<std::string, U64> sums;
    std::string previous;
    for (const char* seed : {"SIM_SEED=1 ", "SIM_SEED=2 ", "SIM_SEED=3 ", "SIM_SEED=4 "}) {
        std::map<std::string, std::string> run = runWithFaults(seed);
        EXPECT_EQ(run, runWithFaults(seed));
        EXPECT_NE(run["number"], previous);
        previous = run["number"];
        // Another schedule meets the same faults
        std::map<std::string, std::string> other =
            runWithFaults(std::string(seed) + "SIM_POLICY=fixed SIM_MODE=priority SIM_CORES=1");
        EXPECT_NE(run["trace"], other["trace"]);
        for (const char* fault : {"drops", "partials", "filefaults"}) {
            EXPECT_EQ(run[fault], other[fault]) << seed << fault;
            sums[fault] += std::stoull(run[fault]);
        }
    }
    EXPECT_GT(sums["drops"], 0);
    EXPECT_GT(sums["partials"], 0);
    EXPECT_GT(sums["filefaults"], 0);
}

TEST(Host, ResultTellsWhetherTheLinkWasTested) {
    EXPECT_EQ(deploy("faults", "5000000 end\n").fields["link"], "ok");
    EXPECT_EQ(deploy("faults", "0 refuse 9000000\n5000000 end\n").fields["link"], "NONE");
    EXPECT_EQ(deploy("faults", "1000000 drop 9000000\n5000000 end\n").fields["link"], "DOWN");
}

TEST(Host, BrokenPipeEndsADeploymentWithoutAHandler) {
    const char* const script = "1000000 close 0\n5000000 end\n";
    EXPECT_EQ(deploy("faults", script).code, 0);
    EXPECT_EQ(deploy("broken-pipe", script).code, 128 + SIGPIPE);
}

TEST(Usage, MistakesInTheScriptAreRefused) {
    for (const char* line :
         {"", "0 cut", "0 cut abc", "0 cut -1", "0 cut 0 0", "-5 cut 0", "x cut 0", "0 cuts 0", "0 up", "0 up zz",
          "0 up 0x1ACF", "0 up 1ac", "0 random 1", "0 random 1 x", "0 end 1", "10000000000000000 cut 0"}) {
        const std::string script = (*line == '\0') ? "" : (std::string(line) + "\n1000000 end\n");
        EXPECT_EQ(deploy("faults", script).code, Kernel::USAGE) << line;
    }
    EXPECT_EQ(deploy("faults", "0 end\n", "SIM_SCRIPT=missing").code, Kernel::USAGE);
    EXPECT_EQ(deploy("faults", "0 end\n", "SIM_SCRIPT=.").code, Kernel::USAGE);
}

TEST(Usage, WhatIsNotModeledIsRefused) {
    EXPECT_EQ(deploy("nothing", "1000000 end\n").code, 0);
    for (const char* use : {"datagram", "receive-timeout", "receive-flags", "send-flags", "half-shutdown"}) {
        EXPECT_EQ(deploy(use, "1000000 end\n").code, Kernel::USAGE) << use;
    }
}

}  // namespace

int main(int argc, char** argv) {
    s_executable = argv[0];
    const std::string argument = (argc == 2) ? argv[1] : "";
    if (argument == "faults") {
        (void)::signal(SIGPIPE, SIG_IGN);
        useLinkAndFile();
    } else if (argument == "broken-pipe") {
        useLinkAndFile();
    } else if (!argument.empty() && (argument[0] != '-')) {
        misuse(argument);
        return 0;
    }
    (void)::signal(SIGPIPE, &countBrokenPipe);
    std::ofstream(SCRIPT_FILE) << SCRIPT;
    (void)::setenv("SIM_SCRIPT", SCRIPT_FILE, 1);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
