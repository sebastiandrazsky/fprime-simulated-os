// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Host.cpp
// \brief model of the host outside the simulated operating system
// ======================================================================
#include "fprime-simulated-os/Os/Simulated/Host.hpp"
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#ifdef __linux__
#include <sys/timerfd.h>
#endif
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "fprime-simulated-os/Os/Simulated/Kernel.hpp"

#ifndef __THROW
#define __THROW  // glibc declares some of the functions below with an exception specification
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0  // older versions of macOS have only SO_NOSIGPIPE
#endif

namespace Os {
namespace Simulated {
namespace Host {

using Kernel::Nanos;
using Kernel::Op;
using Kernel::SECOND;

namespace {

constexpr int FIRST_DESCRIPTOR = 1000000;  // far above the descriptors of the host
constexpr int DESCRIPTORS = 16;
constexpr U64 FAULT_STREAM = 1;  // random stream of the faults in the script
constexpr U64 LINK_STREAM = 2;   // random stream of the behavior of the link
constexpr U64 RAND_STREAM = 3;   // random stream of rand() and random() without a seed
constexpr Nanos STALL = 5 * SECOND;
constexpr Nanos SHUTDOWN_LIMIT = 60 * SECOND;

//! \brief a TCP connection between the deployment and the ground
//!
//! A call that has begun on a connection keeps it, whatever happens to the descriptor in the meantime. The connection
//! ends for the ground when no descriptor and no call is left.
struct Connection : public Kernel::Object {
    bool connected = false;
    bool finished = false;  //!< The ground sends nothing more
    bool closed = false;    //!< and reads nothing more: the next bytes sent to it make it reset the connection
    bool lost = false;      //!< Reset. Nothing moves any more.
    bool shut = false;      //!< The deployment shut the connection down
    bool quiet = false;     //!< SO_NOSIGPIPE is set
    int error = 0;          //!< Reported once by the next call after a reset
    std::deque<U8> up;      //!< Bytes from the ground that the deployment has not received yet
    std::deque<U8> down;    //!< Bytes to the ground that the ground has not read yet
    Nanos read = 0;         //!< Time up to which the ground has read
    Nanos timeout = Kernel::FOREVER;  //!< of a send

    bool live() const { return this->connected && !this->finished && !this->lost && !this->shut; }
};

using ConnectionPtr = std::shared_ptr<Connection>;

struct Action {
    std::string kind;
    std::string argument;
    ConnectionPtr connection;  //!< To be lost at the end of `half`

    U64 number() const { return ::strtoull(this->argument.c_str(), nullptr, 10); }
};

//! The network link and the ground station at its other end
struct Link {
    ConnectionPtr descriptors[DESCRIPTORS];
    std::weak_ptr<Connection> latest;  //!< The connection that the ground works with
    std::multimap<Nanos, Action> script;
    FILE* capture = nullptr;
    Kernel::Random random{0};
    bool cut = false;  //!< The next send finds the connection lost
    Nanos cutRefusal = 0;
    Nanos refusedUntil = 0;
    Nanos pausedUntil = 0;  //!< The ground does not read before
    U64 rate = 0;           //!< Bytes per second that the ground reads, 0 for no limit
    U64 buffer = 65536;     //!< Bytes that a connection holds between a send and the ground
    U64 partialsDue = 0;
    U64 fileFaultsDue = 0;
    // Results
    const char* result = "unfinished";
    Nanos lastDown = 0;  //!< Last time that bytes came down or a connection was made
    Nanos worstGap = 0;
    U64 down = 0;
    U64 lost = 0;
    U64 connections = 0;
    U64 drops = 0;
    U64 failedSends = 0;
    U64 waitingSends = 0;
    U64 sendTimeouts = 0;
    U64 liveCloses = 0;
    U64 partials = 0;
    U64 fileFaults = 0;
};

Link& link() {
    static Link link;
    return link;
}

int fail(int error) {
    errno = error;
    return -1;
}

//! \return the entry of a descriptor of a socket, or nullptr
ConnectionPtr* find(int descriptor) {
    const int index = descriptor - FIRST_DESCRIPTOR;
    return ((index >= 0) && (index < DESCRIPTORS)) ? &link().descriptors[index] : nullptr;
}

//! What a call works on. The descriptor is looked up when the call takes effect for the first time.
struct Target {
    int descriptor;
    ConnectionPtr connection;

    explicit Target(int number) : descriptor(number) {}

    static Kernel::Object* find(void* argument) {
        Target& self = *static_cast<Target*>(argument);
        const ConnectionPtr* const entry = Host::find(self.descriptor);
        if ((self.connection == nullptr) && (entry != nullptr)) {
            self.connection = *entry;
        }
        return self.connection.get();
    }
};

#ifdef __linux__
//! Timer of timerfd_create, which Svc::LinuxTimer reads. One task may read it.
struct Timer {
    bool used = false;
    Nanos next = Kernel::FOREVER;
    Nanos interval = 0;
};

constexpr int FIRST_TIMER = FIRST_DESCRIPTOR + DESCRIPTORS;
Timer timers[DESCRIPTORS];

Timer* findTimer(int descriptor) {
    const int index = descriptor - FIRST_TIMER;
    return ((index >= 0) && (index < DESCRIPTORS) && timers[index].used) ? &timers[index] : nullptr;
}

Nanos nanoseconds(const struct timespec& time) {
    return (static_cast<Nanos>(time.tv_sec) * SECOND) + static_cast<Nanos>(time.tv_nsec);
}
#endif

//! Time at which the ground has read the given number of the bytes that are on their way
Nanos timeToRead(const Connection& connection, size_t bytes) {
    const Nanos start = std::max(connection.read, link().pausedUntil);
    return (link().rate == 0) ? start : (start + ((bytes * SECOND) + link().rate - 1) / link().rate);
}

//! Let the ground read what it can have read by now
void readDown(Connection& connection) {
    Link& state = link();
    const Nanos time = Kernel::now();
    size_t count = 0;
    if (state.rate == 0) {
        count = (state.pausedUntil <= time) ? connection.down.size() : 0;
    } else if (std::max(connection.read, state.pausedUntil) < time) {
        const Nanos reading = time - std::max(connection.read, state.pausedUntil);
        count = std::min(connection.down.size(), static_cast<size_t>(reading * state.rate / SECOND));
    }
    if (count > 0) {
        connection.read = timeToRead(connection, count);
        const Nanos last = std::max(state.lastDown, connection.read);
        const Nanos since = std::max(state.lastDown, std::min(state.pausedUntil, last));
        state.worstGap = std::max(state.worstGap, connection.live() ? (last - since) : 0);
        state.lastDown = last;
        state.down += count;
        const auto end = connection.down.begin() + static_cast<std::ptrdiff_t>(count);
        const std::vector<U8> bytes(connection.down.begin(), end);
        (void)connection.down.erase(connection.down.begin(), end);
        Kernel::observe(bytes.data(), bytes.size());
        if (state.capture != nullptr) {
            (void)::fprintf(state.capture, "%" PRIu64 " ", time / 1000);
            for (const U8 byte : bytes) {
                (void)::fprintf(state.capture, "%02x", byte);
            }
            (void)::fputc('\n', state.capture);
        }
    }
    if (connection.down.empty()) {
        connection.read = time;
    }
}

//! \return the connection that the ground works with, if it is alive
ConnectionPtr linkUp() {
    const ConnectionPtr connection = link().latest.lock();
    return ((connection != nullptr) && connection->live()) ? connection : nullptr;
}

//! Time for which a live link has carried nothing down although the ground reads
Nanos silence() {
    const ConnectionPtr connection = linkUp();
    if (connection == nullptr) {
        return 0;
    }
    readDown(*connection);
    const Nanos since = std::max(link().lastDown, link().pausedUntil);
    const Nanos time = Kernel::now() - std::min(since, Kernel::now());
    link().worstGap = std::max(link().worstGap, time);
    return time;
}

void loseConnection(Kernel::Call& call, Connection& connection) {
    (void)silence();
    link().drops += connection.live() ? 1 : 0;
    link().lost += connection.down.size();
    connection.lost = true;
    connection.error = connection.finished ? 0 : ECONNRESET;  // on Linux the end that was seen first hides the reset
    connection.up.clear();
    connection.down.clear();
    (void)call.wake(connection, true);
}

//! Number of bytes that a transfer moves, at least one
size_t transfer(size_t size) {
    if ((link().partialsDue == 0) || (size < 2)) {
        return size;
    }
    link().partialsDue--;
    link().partials++;
    return 1 + static_cast<size_t>(link().random.below(size - 1));
}

void perform(const Action& action) {
    Link& state = link();
    const Nanos duration = action.number() * 1000;
    const ConnectionPtr connection = (action.connection != nullptr) ? action.connection : linkUp();
    Kernel::Call call(Op::NETWORK, connection.get());
    (void)silence();
    if (action.kind == "up") {
        for (size_t i = 0; i + 1 < action.argument.size(); i += 2) {
            const U8 byte = static_cast<U8>(::strtoul(action.argument.substr(i, 2).c_str(), nullptr, 16));
            if ((connection != nullptr) && connection->live()) {
                connection->up.push_back(byte);
            } else {
                state.lost++;
            }
        }
        if (connection != nullptr) {
            (void)call.wake(*connection, true);
        }
    } else if (action.kind == "drop") {
        state.refusedUntil = std::max(state.refusedUntil, Kernel::now() + duration);
        if ((connection != nullptr) && !connection->lost) {
            loseConnection(call, *connection);
        }
    } else if ((action.kind == "close") || (action.kind == "half")) {
        if ((connection != nullptr) && connection->live()) {
            if ((action.kind == "close") && !connection->down.empty()) {
                loseConnection(call, *connection);  // closed without having read everything
                return;
            }
            state.drops++;
            connection->finished = true;
            connection->closed = action.kind == "close";
            (void)call.wake(*connection, true);
            if (action.kind == "half") {
                state.script.emplace(Kernel::now() + duration, Action{"drop", "0", connection});
            }
        }
    } else if (action.kind == "cut") {
        state.cut = true;
        state.cutRefusal = duration;
    } else if (action.kind == "refuse") {
        state.refusedUntil = Kernel::now() + duration;
    } else if (action.kind == "pause") {
        state.pausedUntil = Kernel::now() + duration;
    } else if (action.kind == "rate") {
        state.rate = action.number();
    } else if (action.kind == "buffer") {
        state.buffer = std::max(action.number(), static_cast<U64>(1));
    } else if (action.kind == "partial") {
        state.partialsDue = action.number();
    } else if (action.kind == "file") {
        state.fileFaultsDue = action.number();
    }
    if ((connection != nullptr) && ((action.kind == "pause") || (action.kind == "rate") || (action.kind == "buffer"))) {
        (void)call.wake(*connection, true);  // a send that waits for room looks again
    }
}

void endRun() {
    const Nanos silent = silence();
    link().result = (link().connections == 0) ? "NONE"
                    : (linkUp() == nullptr)   ? "DOWN"
                    : (silent > STALL)        ? "STALLED"
                                              : "ok";
    struct sigaction handler;
    (void)::sigaction(SIGINT, nullptr, &handler);
    if (handler.sa_handler == SIG_DFL) {
        Kernel::finish(0, "end of script");
    }
    Kernel::expire(Kernel::now() + SHUTDOWN_LIMIT);
    (void)::raise(SIGINT);
}

//! Replace `random <us> <count>` by that many faults within the given time
void addFaults(Nanos time, Nanos duration, U64 count, Kernel::Random& random) {
    static const char* const KINDS[] = {"drop", "cut", "close", "half", "refuse", "pause", "partial", "file"};
    for (U64 i = 0; i < count; i++) {
        const U64 kind = random.below(FW_NUM_ARRAY_ELEMENTS(KINDS));
        const U64 argument = (kind < 6) ? random.below(3000000) : (1 + random.below(8));  // microseconds or calls
        const Nanos start = time + random.below(duration + 1);
        link().script.emplace(start, Action{KINDS[kind], std::to_string(argument), nullptr});
    }
}

//! \return true for decimal digits, few enough that so many microseconds can be counted in nanoseconds
bool isNumber(const std::string& text) {
    return !text.empty() && (text.size() <= 15) && (text.find_first_not_of("0123456789") == std::string::npos);
}

//! \return true for whole bytes in hexadecimal
bool isBytes(const std::string& text) {
    return !text.empty() && ((text.size() % 2) == 0) &&
           (text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos);
}

void readScript(const char* path) {
    static const std::vector<std::string> KINDS = {"up",   "drop",   "cut",     "close", "half",   "refuse", "pause",
                                                   "rate", "buffer", "partial", "file",  "random", "end"};
    Kernel::Random random = Kernel::randomStream(FAULT_STREAM);
    std::ifstream file(path);
    if (file.peek() == std::ifstream::traits_type::eof()) {
        Kernel::refuse("cannot read SIM_SCRIPT, or it is empty: ", path);
    }
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || (line[0] == '#')) {
            continue;
        }
        std::istringstream fields(line);
        std::string start;
        std::string count = "0";
        std::string rest;
        Action action;
        (void)(fields >> start >> action.kind);
        if (action.kind != "end") {
            (void)(fields >> action.argument);
        }
        if (action.kind == "random") {
            count.clear();
            (void)(fields >> count);
        }
        const bool known = std::find(KINDS.begin(), KINDS.end(), action.kind) != KINDS.end();
        const bool usable =
            (action.kind == "end") || ((action.kind == "up") ? isBytes(action.argument) : isNumber(action.argument));
        if (!known || !usable || !isNumber(start) || !isNumber(count) || (fields >> rest)) {
            Kernel::refuse("cannot use this line of SIM_SCRIPT: ", line.c_str());
        }
        const Nanos time = std::stoull(start) * 1000;
        if (action.kind == "random") {
            addFaults(time, action.number() * 1000, std::stoull(count), random);
        } else {
            link().script.emplace(time, action);
        }
    }
}

const char* report() {
    static char text[512];
    const Link& state = link();
    if (state.capture != nullptr) {
        (void)::fflush(state.capture);
    }
    (void)::snprintf(text, sizeof(text),
                     "link=%s down=%" PRIu64 " lost=%" PRIu64 " connections=%" PRIu64 " drops=%" PRIu64
                     " failedsends=%" PRIu64 " waitingsends=%" PRIu64 " sendtimeouts=%" PRIu64 " livecloses=%" PRIu64
                     " partials=%" PRIu64 " filefaults=%" PRIu64 " worstgap=%" PRIu64 ".%03" PRIu64,
                     state.result, state.down, state.lost, state.connections, state.drops, state.failedSends,
                     state.waitingSends, state.sendTimeouts, state.liveCloses, state.partials, state.fileFaults,
                     state.worstGap / SECOND, state.worstGap % SECOND / 1000000);
    return text;
}

//! The ground station
void ground(void*) {
    readScript(::getenv("SIM_SCRIPT"));
    link().random = Kernel::randomStream(LINK_STREAM);
    const char* const capture = ::getenv("SIM_DOWN");
    if (capture != nullptr) {
        link().capture = ::fopen(capture, "w");
        if (link().capture == nullptr) {
            Kernel::refuse("cannot write ", capture);
        }
    }
    Kernel::onReport(&report);
    while (!link().script.empty()) {
        const Nanos time = link().script.begin()->first;
        if (time > Kernel::now()) {
            Kernel::delay(time - Kernel::now());
        }
        const Action action = link().script.begin()->second;
        (void)link().script.erase(link().script.begin());
        if ((action.kind == "drop") || (action.kind == "close") || (action.kind == "half")) {
            // The loss may come anywhere in the activity of the deployment that starts at the scripted time
            for (U64 steps = link().random.below(64); steps > 0; steps--) {
                Kernel::delay(Kernel::charge());
            }
        }
        if (action.kind == "end") {
            endRun();
        } else {
            perform(action);
        }
    }
}

//! Generator behind rand() and random(), which share their sequence
Kernel::Random& hostRandom() {
    static Kernel::Random random = Kernel::randomStream(RAND_STREAM);
    return random;
}

}  // namespace

void use() {}

bool fileFault() {
    if (link().fileFaultsDue == 0) {
        return false;
    }
    link().fileFaultsDue--;
    link().fileFaults++;
    return true;
}

}  // namespace Host

Kernel::Entry Kernel::environment() {
    return (::getenv("SIM_SCRIPT") != nullptr) ? &Host::ground : nullptr;
}

}  // namespace Simulated
}  // namespace Os

// ----------------------------------------------------------------------
// Host functions, defined here for the whole executable
// ----------------------------------------------------------------------

using namespace Os::Simulated;

extern "C" {

// All clocks show the same time, with the resolution of Fw::Time
int clock_gettime(clockid_t, struct timespec* time) __THROW {
    const Kernel::Call call(Kernel::Op::CLOCK, nullptr);
    time->tv_sec = static_cast<time_t>(Host::EPOCH + Kernel::now() / Kernel::SECOND);
    time->tv_nsec = static_cast<long>(Kernel::now() % Kernel::SECOND / 1000 * 1000);
    return 0;
}

int gettimeofday(struct timeval* time, void*) __THROW {
    struct timespec precise;
    (void)clock_gettime(CLOCK_REALTIME, &precise);
    time->tv_sec = precise.tv_sec;
    time->tv_usec = static_cast<suseconds_t>(precise.tv_nsec / 1000);
    return 0;
}

time_t time(time_t* result) __THROW {
    struct timespec precise;
    (void)clock_gettime(CLOCK_REALTIME, &precise);
    if (result != nullptr) {
        *result = precise.tv_sec;
    }
    return precise.tv_sec;
}

// The generators of the C libraries differ between hosts, and programs like to seed them with the time
int rand() __THROW {
    return static_cast<int>(Host::hostRandom().below(static_cast<U64>(RAND_MAX) + 1));
}

void srand(unsigned int seed) __THROW {
    Host::hostRandom() = Kernel::Random(seed);
}

long random() __THROW {
    return static_cast<long>(Host::hostRandom().below(1ULL << 31));
}

void srandom(unsigned int seed) __THROW {
    Host::hostRandom() = Kernel::Random(seed);
}

int statvfs(const char*, struct statvfs* status) __THROW {
    (void)::memset(status, 0, sizeof(*status));
    status->f_frsize = 4096;
    status->f_blocks = 1U << 24;
    status->f_bfree = 1U << 23;
    status->f_bavail = status->f_bfree;
    return 0;
}

int socket(int, int type, int) __THROW {
    if (type != SOCK_STREAM) {
        Kernel::refuse("only sockets of the type SOCK_STREAM are simulated");
    }
    auto connection = std::make_shared<Host::Connection>();
    static U64 created = 0;
    const Kernel::Call call(Kernel::Op::NETWORK, nullptr);
    connection->id = ++created;
    for (int i = 0; i < Host::DESCRIPTORS; i++) {  // the lowest free descriptor, as POSIX requires
        if (Host::link().descriptors[i] == nullptr) {
            Host::link().descriptors[i] = connection;
            return Host::FIRST_DESCRIPTOR + i;
        }
    }
    return Host::fail(EMFILE);
}

int setsockopt(int descriptor, int level, int option, const void* value, socklen_t size) __THROW {
    const Host::ConnectionPtr* const connection = Host::find(descriptor);
    if ((connection == nullptr) || (*connection == nullptr)) {
        return Host::fail(EBADF);
    }
    if (level != SOL_SOCKET) {
        return 0;
    }
    if (option == SO_RCVTIMEO) {
        Kernel::refuse("SO_RCVTIMEO is not simulated");
    }
#ifdef SO_NOSIGPIPE
    if ((option == SO_NOSIGPIPE) && (size == sizeof(int))) {
        int enable = 0;
        (void)::memcpy(&enable, value, sizeof(enable));
        (*connection)->quiet = enable != 0;
    }
#endif
    if ((option == SO_SNDTIMEO) && (size == sizeof(struct timeval))) {
        struct timeval timeout;
        (void)::memcpy(&timeout, value, sizeof(timeout));
        const Kernel::Nanos duration = (static_cast<Kernel::Nanos>(timeout.tv_sec) * Kernel::SECOND) +
                                       (static_cast<Kernel::Nanos>(timeout.tv_usec) * 1000);
        (*connection)->timeout = (duration == 0) ? Kernel::FOREVER : duration;
    }
    return 0;
}

int connect(int descriptor, const struct sockaddr*, socklen_t) {
    Host::Target target(descriptor);
    Host::Link& link = Host::link();
    for (bool asked = false;; asked = true) {
        Kernel::Call call(Kernel::Op::NETWORK, &Host::Target::find, &target);
        if (target.connection == nullptr) {
            return Host::fail(EBADF);
        }
        if (target.connection->connected) {
            return Host::fail(EISCONN);
        }
        if (Kernel::now() < link.refusedUntil) {
            return Host::fail(ECONNREFUSED);
        }
        const Kernel::Nanos answer = asked ? 0 : Kernel::charge();
        if (answer == 0) {
            target.connection->connected = true;
            target.connection->read = Kernel::now();
            link.latest = target.connection;
            link.connections++;
            link.lastDown = Kernel::now();
            return 0;
        }
        call.block(Kernel::now() + answer);
    }
}

ssize_t send(int descriptor, const void* data, size_t size, int flags) {
    if ((flags & ~MSG_NOSIGNAL) != 0) {
        Kernel::refuse("send is only simulated without flags or with MSG_NOSIGNAL");
    }
    Host::Target target(descriptor);
    Host::Link& link = Host::link();
    const U8* const bytes = static_cast<const U8*>(data);
    Kernel::Nanos deadline = Kernel::FOREVER;
    size_t sent = 0;
    int error = 0;
    for (bool waited = false;; waited = true) {
        Kernel::Call call(Kernel::Op::NETWORK, &Host::Target::find, &target);
        if (target.connection == nullptr) {
            return Host::fail(EBADF);
        }
        Host::Connection& connection = *target.connection;
        if (!waited) {
            size = Host::transfer(size);
            deadline = (connection.timeout == Kernel::FOREVER) ? Kernel::FOREVER : (Kernel::now() + connection.timeout);
        }
        if (link.cut && connection.live()) {
            link.cut = false;
            link.refusedUntil = Kernel::now() + link.cutRefusal;
            Host::loseConnection(call, connection);
        }
        if (!connection.connected || connection.lost || connection.shut) {
            link.failedSends++;
            error = (connection.error != 0) ? connection.error : EPIPE;
            if (sent > 0) {
                return static_cast<ssize_t>(sent);  // the next call reports the error
            }
            connection.error = 0;
            break;
        }
        if (connection.closed) {
            Host::loseConnection(call, connection);  // the answer to bytes that nobody reads
            return static_cast<ssize_t>(size);
        }
        Host::readDown(connection);
        const size_t room = link.buffer - std::min(static_cast<size_t>(link.buffer), connection.down.size());
        const size_t count = std::min(room, size - sent);
        (void)connection.down.insert(connection.down.end(), bytes + sent, bytes + sent + count);
        sent += count;
        Host::readDown(connection);
        if (sent == size) {
            return static_cast<ssize_t>(sent);
        }
        if (Kernel::now() >= deadline) {
            link.sendTimeouts++;
            return (sent > 0) ? static_cast<ssize_t>(sent) : Host::fail(EAGAIN);
        }
        link.waitingSends += waited ? 0 : 1;
        const size_t wanted = std::min(static_cast<size_t>(link.buffer), size - sent);
        const size_t excess = (connection.down.size() + wanted) - static_cast<size_t>(link.buffer);
        call.block(std::min(deadline, std::max(Host::timeToRead(connection, excess), Kernel::now() + 1)));
    }
    if ((error == EPIPE) && ((flags & MSG_NOSIGNAL) == 0) && !target.connection->quiet) {
        (void)::raise(SIGPIPE);
    }
    return Host::fail(error);
}

ssize_t recv(int descriptor, void* data, size_t size, int flags) {
    if (flags != 0) {
        Kernel::refuse("recv is only simulated without flags");
    }
    Host::Target target(descriptor);
    for (;;) {  // a task that was woken looks at the connection again, where another receiver may have been faster
        Kernel::Call call(Kernel::Op::NETWORK, &Host::Target::find, &target);
        if (target.connection == nullptr) {
            return Host::fail(EBADF);
        }
        Host::Connection& connection = *target.connection;
        if (connection.error != 0) {
            const int error = connection.error;
            connection.error = 0;
            return Host::fail(error);
        }
        if (!connection.up.empty()) {
            const size_t count = Host::transfer(std::min(size, connection.up.size()));
            const auto end = connection.up.begin() + static_cast<std::ptrdiff_t>(count);
            (void)std::copy(connection.up.begin(), end, static_cast<U8*>(data));
            (void)connection.up.erase(connection.up.begin(), end);
            return static_cast<ssize_t>(count);
        }
        if (connection.finished || connection.lost || connection.shut) {
            return 0;
        }
        if (!connection.connected) {
            return Host::fail(ENOTCONN);
        }
        call.block();
    }
}

int shutdown(int descriptor, int how) __THROW {
    if (how != SHUT_RDWR) {
        Kernel::refuse("shutdown is only simulated with SHUT_RDWR");
    }
    Host::Target target(descriptor);
    Kernel::Call call(Kernel::Op::NETWORK, &Host::Target::find, &target);
    if (target.connection == nullptr) {
        return Host::fail(EBADF);
    }
    if (!target.connection->connected || target.connection->lost) {
        return Host::fail(ENOTCONN);
    }
    (void)Host::silence();
    target.connection->shut = true;
    (void)call.wake(*target.connection, true);
    return 0;
}

// Nobody is woken: on Linux a task that waits in recv or send goes on waiting
int close(int descriptor) {
#ifdef __linux__
    if (Host::Timer* const timer = Host::findTimer(descriptor)) {
        const Kernel::Call call(Kernel::Op::CLOCK, nullptr);
        timer->used = false;
        return 0;
    }
#endif
    Host::ConnectionPtr* const entry = Host::find(descriptor);
    if (entry == nullptr) {
        static int (*const hostClose)(int) = reinterpret_cast<int (*)(int)>(::dlsym(RTLD_NEXT, "close"));
        return hostClose(descriptor);
    }
    Host::Target target(descriptor);
    const Kernel::Call call(Kernel::Op::NETWORK, &Host::Target::find, &target);
    if (target.connection == nullptr) {
        return Host::fail(EBADF);
    }
    (void)Host::silence();
    Host::link().liveCloses += target.connection->live() ? 1 : 0;
    entry->reset();
    return 0;
}

#ifdef __linux__
int timerfd_create(int, int) __THROW {
    const Kernel::Call call(Kernel::Op::CLOCK, nullptr);
    for (int i = 0; i < Host::DESCRIPTORS; i++) {
        if (!Host::timers[i].used) {
            Host::timers[i] = Host::Timer();
            Host::timers[i].used = true;
            return Host::FIRST_TIMER + i;
        }
    }
    return Host::fail(EMFILE);
}

int timerfd_settime(int descriptor, int flags, const struct itimerspec* value, struct itimerspec* previous) __THROW {
    if ((flags != 0) || (previous != nullptr)) {
        Kernel::refuse("timerfd_settime is only simulated for relative times and without the previous value");
    }
    const Kernel::Call call(Kernel::Op::CLOCK, nullptr);
    Host::Timer* const timer = Host::findTimer(descriptor);
    if (timer == nullptr) {
        return Host::fail(EBADF);
    }
    const Kernel::Nanos first = Host::nanoseconds(value->it_value);
    timer->next = (first == 0) ? Kernel::FOREVER : (Kernel::now() + first);
    timer->interval = Host::nanoseconds(value->it_interval);
    return 0;
}

ssize_t read(int descriptor, void* data, size_t size) {
    Host::Timer* const timer = Host::findTimer(descriptor);
    if (timer == nullptr) {
        static ssize_t (*const hostRead)(int, void*, size_t) =
            reinterpret_cast<ssize_t (*)(int, void*, size_t)>(::dlsym(RTLD_NEXT, "read"));
        return hostRead(descriptor, data, size);
    }
    if ((timer->next == Kernel::FOREVER) || (size < sizeof(U64))) {
        Kernel::refuse("read of a timerfd that is not armed, or into less than 8 bytes");
    }
    {
        Kernel::Call call(Kernel::Op::CLOCK, nullptr);
        if (timer->next > Kernel::now()) {
            call.block(timer->next);
        }
    }
    // All expirations since the last read, as on Linux
    const U64 count = (timer->interval == 0) ? 1 : (1 + ((Kernel::now() - timer->next) / timer->interval));
    timer->next = (timer->interval == 0) ? Kernel::FOREVER : (timer->next + (count * timer->interval));
    (void)::memcpy(data, &count, sizeof(count));
    return static_cast<ssize_t>(sizeof(count));
}
#endif

}  // extern "C"

#ifdef __APPLE__
// Here the C++ library reads the clock within its own image, where the functions above do not reach
std::chrono::system_clock::time_point std::chrono::system_clock::now() noexcept {
    struct timespec precise;
    (void)clock_gettime(CLOCK_REALTIME, &precise);
    return time_point(seconds(precise.tv_sec) + microseconds(precise.tv_nsec / 1000));
}

std::chrono::steady_clock::time_point std::chrono::steady_clock::now() noexcept {
    return time_point(system_clock::now().time_since_epoch());
}
#endif
