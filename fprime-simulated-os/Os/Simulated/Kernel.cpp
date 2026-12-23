// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Kernel.cpp
// \brief execution model of the simulated operating system
// ======================================================================
#include "fprime-simulated-os/Os/Simulated/Kernel.hpp"
#include <dlfcn.h>
#include <unistd.h>
#include <Fw/Types/Assert.hpp>
#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "fprime-simulated-os/Os/Simulated/Context.hpp"

namespace Os {
namespace Simulated {
namespace Kernel {

static constexpr U32 NO_CORE = std::numeric_limits<U32>::max();
static constexpr U64 TIMER = std::numeric_limits<U64>::max();  // cause of a wake-up at a deadline
static constexpr Nanos SHORT_CHARGE = 20000;                   // most steps are charged at most this much
static constexpr U64 STALLED_CALLS = 1000000;                  // calls at one instant that count as a livelock
static constexpr U64 FIRST_ANONYMOUS = 1ULL << 48;             // ids of objects outside the executable

struct Task : public Object {
    enum State { READY, BLOCKED, DONE };

    U32 number = 0;
    U32 priority = 0;
    std::string name;
    Entry entry = nullptr;
    void* argument = nullptr;
    Context* context = nullptr;
    State state = READY;
    U32 core = NO_CORE;
    Nanos remaining = 0;       //!< Processor time still to be received before the current step ends
    Op op = Op::START;         //!< Last call
    Object* object = nullptr;  //!< and its object, which the task waits for while it is BLOCKED
    U64 objectId = 0;          //!< Outlives the object
    Nanos since = 0;           //!< Start of the wait
    Nanos deadline = FOREVER;  //!< End of the wait
    U32 urgency = 0;           //!< Effective priority, valid after Scheduler::inherit
    I64 place = 0;             //!< Order among equals in the mode `fifo`, of ready tasks and of those that wait
    bool chosen = false;       //!< Used while cores are assigned
    U64 rank = 0;              //!< Order among equals under the policy `pct`

    //! \return the owner of the mutex that this task waits for, if any
    Task* blocker() const {
        return ((this->state == BLOCKED) && (this->op == Op::LOCK)) ? static_cast<Lock*>(this->object)->owner : nullptr;
    }
};

namespace {

U64 mix(U64 hash, U64 value) {
    return Random(hash ^ (value * 0xFF51AFD7ED558CCDULL)).next();
}

U64 setting(const char* name, U64 fallback, U64 highest = 1000000000) {
    const char* const text = ::getenv(name);
    if (text == nullptr) {
        return fallback;
    }
    char* end = nullptr;
    errno = 0;
    const U64 value = ::strtoull(text, &end, 10);
    if ((*text < '0') || (*text > '9') || (*end != '\0') || (errno != 0) || (value > highest)) {
        refuse("not a number, or too large: ", name);
    }
    return value;
}

const char* setting(const char* name, const std::vector<const char*>& values) {
    const char* const text = ::getenv(name);
    std::string message = std::string(name) + " must be one of";
    for (const char* value : values) {
        if ((text == nullptr) || (::strcmp(text, value) == 0)) {
            return value;
        }
        message += std::string(" ") + value;
    }
    refuse(message.c_str());
}

class Scheduler {
  public:
    static Scheduler& instance();

    Task* create(const char* name, U32 priority, Entry entry, void* argument);
    void start(Task& task, size_t stack);
    [[noreturn]] void exitTask();

    //! Op step of the running task: returns when the call takes effect
    void call(Op op, Call::Find find, void* argument, U64 number = 0);
    void resume();  //!< Resume step of the running task: returns when its code continues
    void block(Nanos deadline);
    bool wake(Object& object, bool all);
    void own(Lock& lock, Task& task);
    void release(Lock& lock);  //!< Without waking a waiter
    Nanos charge();

    void report(int code, const char* reason);
    [[noreturn]] void finish(int code, const char* reason);

    Task* m_current = nullptr;
    Nanos m_clock = 0;
    Nanos m_expiry = FOREVER;
    U64 m_seed;
    U64 m_output = 0;
    const char* (*m_onReport)() = nullptr;

  private:
    enum class Event { NEW, CHARGE, ON, OFF, OP, BLOCK, READY, OWN, FREE, END };
    enum class Ending { EXIT, ASSERT, DEADLOCK, LIMIT, SIGNAL };

    Scheduler();
    static void body(void* task);
    //! \return true for a task that does not compete for the cores
    bool isOutside(const Task& task) const { return m_shared && (task.priority == ENVIRONMENT); }
    void begin(Task& task);  //!< Begin a step
    void end(Task& task, Op op, U64 object);
    void schedule();  //!< Let the model decide which task ends its step next, and run it
    void inherit();
    void assignCores();
    void advance();
    void wakeTask(Task& task, U64 cause);
    void leaveCore(Task& task);
    Task* choose(const std::vector<Task*>& equals);
    Task* mostUrgent();  //!< Of m_equals
    U64 identify(Object& object);
    void event(const Task& task, Event event, U64 first, U64 second = 0, U64 third = 0);
    std::string describe(const Task& task);
    [[noreturn]] void deadlock(const char* reason);

    U32 m_cores;
    const char* m_mode;
    const char* m_policy;
    bool m_fifo;
    bool m_shared;
    bool m_fixed;                //!< No more random choices
    bool m_ranked;               //!< Policy `pct`
    Nanos m_limit;               //!< L: longest charge
    U64 m_long;                  //!< p: one call in this many has a long charge
    U64 m_until;                 //!< Call after which the policy becomes `fixed`
    U64 m_depth;                 //!< d: one more than the number of rank changes
    U64 m_length;                //!< Number of calls in which the ranks change
    std::vector<U64> m_changes;  //!< Ends of steps at which the rank of the task changes
    Random m_random;
    std::vector<Task*> m_tasks;    //!< Tasks that have not exited, by number
    std::vector<Task*> m_exited;   //!< The others, which may still be joined
    std::vector<Task*> m_equals;   //!< Candidates of the choice that is being made
    std::vector<Task*> m_running;  //!< Task on each core. The last one is for a task outside.
    U32 m_created = 0;
    I64 m_front = 0;       //!< Place of the task that was preempted last
    I64 m_back = 0;        //!< Place of the task that became ready or began to wait last
    U64 m_steps = 0;       //!< Steps that have ended
    U64 m_points = 0;      //!< Calls
    U64 m_pointsHere = 0;  //!< Calls since time last moved
    U64 m_switches = 0;
    U64 m_sequence = 0;
    U64 m_hash = 0;
    U64 m_order = 0;
    U64 m_anonymous = 0;
    const void* m_image = nullptr;
    FILE* m_trace = nullptr;
    bool m_reported = false;
};

Object* itself(void* object) {
    return static_cast<Object*>(object);
}

void onSignal(int signal) {
    const std::string reason = "signal " + std::to_string(signal);
    Scheduler::instance().finish(128 + signal, reason.c_str());
}

void onExit() {
    Scheduler::instance().report(0, "exit");
}

Scheduler& Scheduler::instance() {
    // Created at the first call, usually during static initialization, and never destroyed
    static Scheduler* const scheduler = new Scheduler();
    if (!scheduler->m_current->context->isCaller()) {
        refuse("call from a thread that was not started with Os::Task");
    }
    return *scheduler;
}

Scheduler::Scheduler()
    : m_seed(setting("SIM_SEED", 1, FOREVER)),
      m_cores(static_cast<U32>(setting("SIM_CORES", 2, 1024))),
      m_mode(setting("SIM_MODE", {"fifo", "priority", "shared"})),
      m_policy(setting("SIM_POLICY", {"legal", "pct", "uniform", "fixed"})),
      m_fifo(::strcmp(m_mode, "fifo") == 0),
      m_shared(::strcmp(m_mode, "shared") == 0),
      m_fixed(::strcmp(m_policy, "fixed") == 0),
      m_ranked(::strcmp(m_policy, "pct") == 0),
      m_limit((m_ranked || (::strcmp(m_policy, "legal") == 0)) ? (setting("SIM_CHARGE_US", 100000) * 1000) : 0),
      m_long((m_limit > 0) ? setting("SIM_LONG", 100) : 0),
      m_until(setting("SIM_UNTIL", FOREVER, FOREVER)),
      m_depth(m_ranked ? setting("SIM_PCT", 3) : 0),
      m_length(m_ranked ? setting("SIM_PCT_STEPS", 100000) : 0),
      m_random(mix(0, m_seed)) {
    if ((m_cores == 0) || (m_ranked && ((m_depth == 0) || (m_length == 0)))) {
        refuse("SIM_CORES, SIM_PCT and SIM_PCT_STEPS must be at least 1");
    }
    (void)setting("SIM_BACKEND", {"fiber", "thread"});  // which Context reads
    m_running.resize(m_cores + 1, nullptr);
    for (U64 i = 1; i < m_depth; i++) {
        m_changes.push_back(1 + m_random.below(2 * m_length));  // a call has two steps
    }
    Dl_info info;
    if (::dladdr(reinterpret_cast<const void*>(&onExit), &info) != 0) {
        m_image = info.dli_fbase;
    }
    const char* const trace = ::getenv("SIM_TRACE");
    if (trace != nullptr) {
        m_trace = ::fopen(trace, "w");
        if (m_trace == nullptr) {
            refuse("cannot write ", trace);
        }
        (void)::fprintf(m_trace, "H 3 %" PRIu32 " %" PRIu64 " %s %s %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
                        m_cores, m_limit, m_mode, m_policy, m_long, m_depth, m_length, m_seed);
    }
    m_current = this->create("main", 0, nullptr, nullptr);
    m_current->context = new Context(nullptr, nullptr, 0);
    const Entry outside = environment();
    if (outside != nullptr) {
        this->start(*this->create("ground", ENVIRONMENT, outside, nullptr), 0);
    }
    (void)::atexit(&onExit);
    for (int signal : {SIGABRT, SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGPIPE}) {
        void (*const previous)(int) = ::signal(signal, &onSignal);
        if (previous != SIG_DFL) {
            (void)::signal(signal, previous);  // keep the handlers of a sanitizer
        }
    }
}

// ----------------------------------------------------------------------
// Tasks
// ----------------------------------------------------------------------

Task* Scheduler::create(const char* name, U32 priority, Entry entry, void* argument) {
    Task* const task = new Task();
    task->number = m_created++;
    task->id = task->number;
    task->priority = priority;
    task->name = name;
    std::replace_if(task->name.begin(), task->name.end(), [](char c) { return (c <= ' ') || (c > '~'); }, '_');
    task->entry = entry;
    task->argument = argument;
    task->rank = m_random.next() | (1ULL << 63);  // above the ranks given by changes
    task->place = ++m_back;
    m_tasks.push_back(task);
    this->event(*task, Event::NEW, priority);
    return task;
}

void Scheduler::start(Task& task, size_t stack) {
    task.context = new Context(&Scheduler::body, &task, stack);
    this->begin(task);
}

void Scheduler::body(void* argument) {
    Task* const task = static_cast<Task*>(argument);
    // The first step of a task ends here: it is charged for coming to life
    Scheduler::instance().end(*task, Op::RESUME, 0);
    errno = 0;
    task->entry(task->argument);
    Scheduler::instance().exitTask();
}

void Scheduler::exitTask() {
    Task& self = *m_current;
    this->call(Op::EXIT, &itself, static_cast<Object*>(&self));
    self.state = Task::DONE;
    this->leaveCore(self);
    m_tasks.erase(std::find(m_tasks.begin(), m_tasks.end(), &self));
    m_exited.push_back(&self);
    (void)this->wake(self, true);
    this->schedule();
    FW_ASSERT(false);  // a task that has exited is never chosen again
    ::abort();
}

// ----------------------------------------------------------------------
// Execution model
// ----------------------------------------------------------------------

void Scheduler::begin(Task& task) {
    task.remaining = (task.priority == ENVIRONMENT) ? 0 : this->charge();
    this->event(task, Event::CHARGE, task.remaining);
}

void Scheduler::call(Op op, Call::Find find, void* argument, U64 number) {
    Task& self = *m_current;
    this->begin(self);
    this->schedule();

    m_points++;
    Object* const object = find(argument);
    self.op = op;
    self.object = object;
    self.objectId = (op == Op::START) ? m_created  // a start names the task it creates
                                      : ((object != nullptr) ? this->identify(*object) : number);
    this->end(self, op, self.objectId);
    if (object != nullptr) {
        // A sum over all objects, so that the order of calls on different objects does not matter
        m_order -= mix(object->id, object->order);
        object->order = mix(object->order, (static_cast<U64>(self.number) << 8) | static_cast<U64>(op));
        m_order += mix(object->id, object->order);
    }
    m_fixed = m_fixed || (m_points >= m_until);
    if (++m_pointsHere > STALLED_CALLS) {
        this->finish(NO_PROGRESS, "a million calls without time passing");
    }
}

void Scheduler::resume() {
    this->begin(*m_current);
    this->schedule();
    this->end(*m_current, Op::RESUME, 0);
}

void Scheduler::end(Task& task, Op op, U64 object) {
    this->event(task, Event::OP, static_cast<U64>(op), object);
    m_steps++;
    for (size_t i = 0; i < m_changes.size(); i++) {
        if (m_changes[i] == m_steps) {
            task.rank = i;
        }
    }
}

Nanos Scheduler::charge() {
    if (m_fixed || (m_limit == 0)) {
        return 0;
    }
    // A call consists of two steps, each of which is long in one of 2p cases
    if ((m_limit <= SHORT_CHARGE) || (m_long == 0) || (m_random.below(2 * m_long) != 0)) {
        return m_random.below(std::min(m_limit, SHORT_CHARGE) + 1);
    }
    // Every doubling of the short charge is equally likely, in integers so that all hosts draw the same
    U64 doublings = 0;
    while ((SHORT_CHARGE << (doublings + 1)) < m_limit) {
        doublings++;
    }
    const Nanos shortest = SHORT_CHARGE << m_random.below(doublings + 1);
    return shortest + m_random.below(std::min(shortest, m_limit - shortest) + 1);
}

void Scheduler::block(Nanos deadline) {
    Task& task = *m_current;
    task.state = Task::BLOCKED;
    task.since = m_clock;
    task.deadline = deadline;
    task.place = ++m_back;
    this->event(task, Event::BLOCK, static_cast<U64>(task.op), task.objectId, deadline);
    this->leaveCore(task);
    for (const Task* owner = task.blocker(); owner != nullptr; owner = owner->blocker()) {
        if (owner == &task) {
            this->deadlock("tasks own and wait for mutexes in a cycle");
        }
    }
}

bool Scheduler::wake(Object& object, bool all) {
    bool woken = false;
    do {
        m_equals.clear();
        for (Task* task : m_tasks) {
            if ((task->state == Task::BLOCKED) && (task->object == &object)) {
                m_equals.push_back(task);
            }
        }
        if (m_equals.empty()) {
            break;
        }
        this->inherit();
        this->wakeTask(*this->mostUrgent(), m_current->number);
        woken = true;
    } while (all);
    return woken;
}

void Scheduler::wakeTask(Task& task, U64 cause) {
    task.state = Task::READY;
    task.place = ++m_back;
    this->event(task, Event::READY, cause);
    if (task.op == Op::LOCK) {
        this->own(*static_cast<Lock*>(task.object), task);
    }
}

void Scheduler::own(Lock& lock, Task& task) {
    lock.owner = &task;
    this->event(task, Event::OWN, lock.id);
}

void Scheduler::release(Lock& lock) {
    this->event(*lock.owner, Event::FREE, lock.id);
    lock.owner = nullptr;
}

void Scheduler::schedule() {
    Task& self = *m_current;
    m_equals.clear();
    while (m_equals.empty()) {
        for (Task* task : m_tasks) {
            if ((task->state == Task::BLOCKED) && (task->deadline <= m_clock)) {
                this->wakeTask(*task, TIMER);
            }
        }
        this->assignCores();
        // Tasks on different cores run in parallel: any of those that have received their charge may be the next to act
        m_equals.clear();
        for (Task* task : m_tasks) {
            if ((task->core != NO_CORE) && (task->remaining == 0)) {
                m_equals.push_back(task);
            }
        }
        if (m_equals.empty()) {
            this->advance();
        }
    }
    Task& next = *this->choose(m_equals);
    if (&next != &self) {
        m_switches++;
        m_current = &next;
        self.context->switchTo(*next.context, self.state == Task::DONE);
    }
}

void Scheduler::inherit() {
    for (Task* task : m_tasks) {
        task->urgency = m_shared ? 0 : task->priority;
    }
    // Whoever owns what a task waits for is at least as urgent as that task, along the whole chain of owners
    for (const Task* task : m_tasks) {
        for (Task* owner = task->blocker(); (owner != nullptr) && (owner->urgency < task->urgency);
             owner = owner->blocker()) {
            owner->urgency = task->urgency;
        }
    }
}

void Scheduler::assignCores() {
    this->inherit();
    for (Task* task : m_tasks) {
        task->chosen = this->isOutside(*task) && (task->state == Task::READY);
    }
    for (U32 i = 0; i < m_cores; i++) {
        m_equals.clear();
        for (Task* task : m_tasks) {
            if ((task->state == Task::READY) && !task->chosen) {
                m_equals.push_back(task);
            }
        }
        if (m_equals.empty()) {
            break;
        }
        this->mostUrgent()->chosen = true;
    }
    for (Task* task : m_tasks) {
        if ((task->core != NO_CORE) && !task->chosen) {
            this->event(*task, Event::OFF, task->core);
            this->leaveCore(*task);
            task->place = --m_front;
        }
    }
    for (Task* task : m_tasks) {
        if ((task->core == NO_CORE) && task->chosen) {
            const auto core =
                this->isOutside(*task) ? (m_running.end() - 1) : std::find(m_running.begin(), m_running.end(), nullptr);
            *core = task;
            task->core = static_cast<U32>(core - m_running.begin());
            this->event(*task, Event::ON, task->core);
        }
    }
}

void Scheduler::advance() {
    Nanos next = FOREVER;
    for (const Task* task : m_tasks) {
        if (task->core != NO_CORE) {
            next = std::min(next, m_clock + task->remaining);
        } else if (task->state == Task::BLOCKED) {
            next = std::min(next, task->deadline);
        }
    }
    if (next == FOREVER) {
        this->deadlock("no task can run and no timer is pending");
    }
    if (next > m_expiry) {
        this->finish(TIME_LIMIT, "time limit");
    }
    for (Task* task : m_running) {
        if (task != nullptr) {
            task->remaining -= next - m_clock;
        }
    }
    m_clock = next;
    m_pointsHere = 0;
}

void Scheduler::leaveCore(Task& task) {
    if (task.core != NO_CORE) {
        m_running[task.core] = nullptr;
        task.core = NO_CORE;
    }
}

Task* Scheduler::mostUrgent() {
    U32 highest = 0;
    for (const Task* task : m_equals) {
        highest = std::max(highest, task->urgency);
    }
    m_equals.erase(
        std::remove_if(m_equals.begin(), m_equals.end(), [=](const Task* task) { return task->urgency != highest; }),
        m_equals.end());
    if (!m_fifo) {
        return this->choose(m_equals);
    }
    // A task keeps its core against an equal one
    return *std::min_element(m_equals.begin(), m_equals.end(), [](const Task* a, const Task* b) {
        const bool running = a->core != NO_CORE;
        return (running != (b->core != NO_CORE)) ? running : (a->place < b->place);
    });
}

Task* Scheduler::choose(const std::vector<Task*>& equals) {
    if (m_fixed || (equals.size() == 1)) {
        return equals.front();
    }
    if (m_ranked) {
        return *std::max_element(equals.begin(), equals.end(),
                                 [](const Task* a, const Task* b) { return a->rank < b->rank; });
    }
    return equals[m_random.below(equals.size())];
}

// ----------------------------------------------------------------------
// Trace and reports
// ----------------------------------------------------------------------

U64 Scheduler::identify(Object& object) {
    if (object.id == 0) {
        // The offset in the executable depends neither on the schedule nor on address randomization
        Dl_info info;
        if ((::dladdr(&object, &info) != 0) && (info.dli_fbase == m_image)) {
            object.id = static_cast<U64>(reinterpret_cast<const char*>(&object) - static_cast<const char*>(m_image));
        } else {
            object.id = FIRST_ANONYMOUS + m_anonymous++;
        }
    }
    return object.id;
}

void Scheduler::event(const Task& task, Event event, U64 first, U64 second, U64 third) {
    static const char* const NAMES[] = {"new", "charge", "on", "off", "op", "block", "ready", "own", "free", "end"};
    static const char* const ENDINGS[] = {"exit", "assert", "deadlock", "limit", "signal"};
    m_sequence++;
    m_hash = mix(mix(m_hash, m_clock), (static_cast<U64>(task.number) << 8) | static_cast<U64>(event));
    m_hash = mix(mix(mix(m_hash, first), second), third);
    if (m_trace == nullptr) {
        return;
    }
    (void)::fprintf(m_trace, "%" PRIu64 " %" PRIu64 " %" PRIu32 " %s ", m_sequence, m_clock, task.number,
                    NAMES[static_cast<int>(event)]);
    if ((event == Event::OP) || (event == Event::BLOCK)) {
        (void)::fprintf(m_trace, "%c %" PRIu64, static_cast<char>(first), second);
    } else if (first == TIMER) {
        (void)::fprintf(m_trace, "t");
    } else {
        (void)::fprintf(m_trace, "%" PRIu64, first);
    }
    if (event == Event::NEW) {
        (void)::fprintf(m_trace, " %s", task.name.c_str());
    } else if (event == Event::BLOCK) {
        (void)::fprintf(m_trace, (third == FOREVER) ? " -" : " %" PRIu64, third);
    } else if (event == Event::END) {
        (void)::fprintf(m_trace, " %s", ENDINGS[second]);
    }
    (void)::fputc('\n', m_trace);
}

//! Object of the last call or of the wait of a task. The object of a call that is over may be gone.
std::string Scheduler::describe(const Task& task) {
    if (task.object == nullptr) {
        return "timer";
    }
    for (const std::vector<Task*>* tasks : {&m_tasks, &m_exited}) {
        for (const Task* other : *tasks) {
            if (other == task.object) {
                return "task " + other->name;
            }
        }
    }
    Dl_info info;
    std::string text = "object " + std::to_string(task.objectId);
    if ((task.objectId < FIRST_ANONYMOUS) && (::dladdr(task.object, &info) != 0) && (info.dli_sname != nullptr)) {
        text += std::string(" (") + info.dli_sname + "+" +
                std::to_string(reinterpret_cast<const char*>(task.object) - static_cast<const char*>(info.dli_saddr)) +
                ")";
    }
    return text;
}

void Scheduler::deadlock(const char* reason) {
    (void)::fprintf(stderr, "SIM DEADLOCK %s\n", reason);
    this->finish(DEADLOCK, "deadlock");
}

void Scheduler::report(int code, const char* reason) {
    if (m_reported) {
        return;
    }
    m_reported = true;
    const Ending ending = (code == DEADLOCK)                                ? Ending::DEADLOCK
                          : ((code == TIME_LIMIT) || (code == NO_PROGRESS)) ? Ending::LIMIT
                          : (code == (128 + SIGABRT))                       ? Ending::ASSERT
                          : (code > 128)                                    ? Ending::SIGNAL
                                                                            : Ending::EXIT;
    this->event(*m_current, Event::END, m_sequence + 1, static_cast<U64>(ending));
    if (code != 0) {
        (void)::fprintf(stderr, "SIM AT point=%" PRIu64 " time=%" PRIu64 " task=%" PRIu32 " name=%s last=%c on %s\n",
                        m_points, m_clock, m_current->number, m_current->name.c_str(), static_cast<char>(m_current->op),
                        this->describe(*m_current).c_str());
        for (const Task* task : m_tasks) {
            if (task->state != Task::BLOCKED) {
                (void)::fprintf(stderr, "SIM   %s (task %" PRIu32 ") is ready\n", task->name.c_str(), task->number);
                continue;
            }
            const Task* const owner = task->blocker();
            (void)::fprintf(stderr, "SIM   %s (task %" PRIu32 ") waits in %c for %s since %" PRIu64 "%s%s\n",
                            task->name.c_str(), task->number, static_cast<char>(task->op),
                            this->describe(*task).c_str(), task->since, (owner != nullptr) ? ", owned by " : "",
                            (owner != nullptr) ? owner->name.c_str() : "");
        }
    }
    (void)::fprintf(stderr,
                    "SIM seed=%" PRIu64 " cores=%" PRIu32 " mode=%s policy=%s L=%" PRIu64 " p=%" PRIu64 " d=%" PRIu64
                    " steps=%" PRIu64 " trace=%016" PRIx64 " order=%016" PRIx64 " output=%016" PRIx64 " points=%" PRIu64
                    " switches=%" PRIu64 " tasks=%" PRIu32 " virtual=%" PRIu64 ".%09" PRIu64 " end=\"%s\" %s\n",
                    m_seed, m_cores, m_mode, m_policy, m_limit / 1000, m_long, m_depth, m_length, m_hash, m_order,
                    m_output, m_points, m_switches, m_created, m_clock / SECOND, m_clock % SECOND, reason,
                    (m_onReport != nullptr) ? m_onReport() : "");
    if (m_trace != nullptr) {
        (void)::fclose(m_trace);
        m_trace = nullptr;
    }
}

void Scheduler::finish(int code, const char* reason) {
    this->report(code, reason);
    (void)::fflush(nullptr);
    ::_exit(code);
}

}  // namespace

// ----------------------------------------------------------------------
// Interface
// ----------------------------------------------------------------------

U64 Random::next() {
    m_state += 0x9E3779B97F4A7C15ULL;
    U64 z = m_state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

// All fibers share one errno, and writing the trace may change it
Call::Call(Op op, Object* object) : Call(op, &itself, object) {}

Call::Call(Op op, Nanos duration) {
    const int error = errno;
    Scheduler::instance().call(op, &itself, nullptr, duration);
    errno = error;
}

Call::Call(Op op, Find find, void* argument) {
    const int error = errno;
    Scheduler::instance().call(op, find, argument);
    errno = error;
}

Call::~Call() {
    const int error = errno;
    Scheduler::instance().resume();
    errno = error;
}

void Call::block(Nanos deadline) {
    Scheduler::instance().block(deadline);
}

void Call::waitForDevice() {
    const Nanos duration = Scheduler::instance().charge();
    if (duration > SHORT_CHARGE) {
        this->block(now() + duration);
    }
}

bool Call::wake(Object& object, bool all) {
    return Scheduler::instance().wake(object, all);
}

__attribute__((weak)) Entry environment() {
    return nullptr;
}

void spawn(Task*& task, const char* name, U32 priority, Entry entry, void* argument, size_t stack) {
    const Call call(Op::START, nullptr);
    Scheduler& scheduler = Scheduler::instance();
    task = scheduler.create(name, priority, entry, argument);
    scheduler.start(*task, stack);
}

void join(Task& task) {
    Call call(Op::JOIN, &task);
    if (task.state != Task::DONE) {
        call.block();
    }
}

U32 priority() {
    return Scheduler::instance().m_current->priority;
}

void delay(Nanos duration) {
    duration = std::min(duration, FOREVER / 2);
    Call call(Op::DELAY, duration);
    call.block(now() + duration);
}

Nanos now() {
    return Scheduler::instance().m_clock;
}

Nanos charge() {
    return Scheduler::instance().charge();
}

Random randomStream(U64 id) {
    return Random(mix(mix(0, Scheduler::instance().m_seed), id));
}

bool lock(Lock& lock) {
    Scheduler& scheduler = Scheduler::instance();
    if (lock.owner == scheduler.m_current) {
        return false;
    }
    Call call(Op::LOCK, &lock);
    if (lock.owner == nullptr) {
        scheduler.own(lock, *scheduler.m_current);
    } else {
        call.block();
    }
    return true;
}

bool unlock(Lock& lock) {
    Scheduler& scheduler = Scheduler::instance();
    if (lock.owner != scheduler.m_current) {
        return false;
    }
    Call call(Op::UNLOCK, &lock);
    scheduler.release(lock);
    (void)call.wake(lock, false);
    return true;
}

bool wait(Object& condition, Lock& lock) {
    Scheduler& scheduler = Scheduler::instance();
    if (lock.owner != scheduler.m_current) {
        return false;
    }
    {
        Call call(Op::WAIT, &condition);
        scheduler.release(lock);
        call.block();
        (void)call.wake(lock, false);
    }
    return Kernel::lock(lock);
}

void notify(Object& condition, bool all) {
    Call call(all ? Op::NOTIFY_ALL : Op::NOTIFY, &condition);
    (void)call.wake(condition, all);
}

void observe(const void* data, size_t size) {
    Scheduler& scheduler = Scheduler::instance();
    scheduler.m_output = mix(scheduler.m_output, scheduler.m_clock);
    for (size_t i = 0; i < size; i++) {
        scheduler.m_output = (scheduler.m_output ^ static_cast<const U8*>(data)[i]) * 0x100000001B3ULL;
    }
}

void expire(Nanos time) {
    Scheduler::instance().m_expiry = time;
}

void onReport(const char* (*report)()) {
    Scheduler::instance().m_onReport = report;
}

void finish(int code, const char* reason) {
    Scheduler::instance().finish(code, reason);
}

void refuse(const char* message, const char* detail) {
    (void)::fprintf(stderr, "SIM error: %s%s\n", message, detail);
    ::_exit(USAGE);
}

}  // namespace Kernel
}  // namespace Simulated
}  // namespace Os
