// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Kernel.hpp
// \brief execution model of the simulated operating system
//
// Runs the tasks of a deployment on N modeled cores in virtual time. One task executes at a time, control changes hands
// only inside the calls below, and every choice is drawn from one seed. The model and the SIM_* environment variables
// that configure it are described in docs/sdd.md. This is a tool for the development host, not flight code.
// ======================================================================
#ifndef OS_SIMULATED_KERNEL_HPP
#define OS_SIMULATED_KERNEL_HPP

#include <Fw/FPrimeBasicTypes.hpp>
#include <cstddef>
#include <limits>

namespace Os {
namespace Simulated {
namespace Kernel {

using Nanos = U64;              //!< Virtual time in nanoseconds, from the start of the run
using Entry = void (*)(void*);  //!< First function of a task

static constexpr Nanos SECOND = 1000000000U;
static constexpr Nanos FOREVER = std::numeric_limits<Nanos>::max();

//! Priority of the task that models the world outside the processor: above every priority a task can be started with.
//! Its steps are never charged processor time.
static constexpr U32 ENVIRONMENT = 256;

//! The ends of steps, by their letter in the trace: the calls into the simulator, and RESUME
enum class Op : char {
    START = 'S',
    EXIT = 'X',
    JOIN = 'J',
    LOCK = 'L',
    UNLOCK = 'U',
    WAIT = 'W',
    NOTIFY = 'N',
    NOTIFY_ALL = 'A',
    TAKE = 'G',
    POST = 'P',
    DELAY = 'D',
    CLOCK = 'C',
    NETWORK = 'I',
    FILE = 'F',
    RESUME = 'R'
};

//! Something calls are made on and tasks wait for. The kernel fills it in at its first use.
struct Object {
    U64 id = 0;     //!< Offset in the executable, or order of first use for objects on a stack or heap
    U64 order = 0;  //!< Hash of the calls made on this object, in their order
};

struct Task;

//! Mutual exclusion lock. Its owner is as urgent as the most urgent task that waits for it.
struct Lock : public Object {
    Task* owner = nullptr;
};

//! \brief a call of the running task into the simulator
//!
//! The constructor returns when the call takes effect. The code in the scope of the object is the effect: no other task
//! runs in between, and only there can tasks be woken. The destructor returns when the task continues after the call,
//! which happens later than the effect by the processor time charged for that, and not before the end of the wait if
//! the call blocks.
class Call {
  public:
    //! Tells on what a call is made, at the moment at which the call takes effect
    using Find = Object* (*)(void* argument);

    Call(Op op, Object* object);
    Call(Op op, Nanos duration);  //!< For a call without an object, whose duration the trace shows instead
    Call(Op op, Find find, void* argument);
    ~Call();
    Call(const Call& other) = delete;
    Call& operator=(const Call& other) = delete;

    //! Let the task wait on the object of the call, until it is woken or until the deadline
    void block(Nanos deadline = FOREVER);

    //! Sometimes let the task wait for a device of the host, for as long as a long charge
    void waitForDevice();

    //! \brief wake the most urgent task that waits on an object, or all of them
    //!
    //! A task that waits for a lock owns it when it is woken. Other tasks get nothing: they have to look again when
    //! they run, and may find that another task was faster.
    //! \return true if a task was woken
    bool wake(Object& object, bool all);
};

//! Generator of the seeded choices (splitmix64)
class Random {
  public:
    explicit Random(U64 seed) : m_state(seed) {}
    U64 next();
    U64 below(U64 bound) { return this->next() % bound; }

  private:
    U64 m_state;
};

//! \brief start a task
//!
//! \param task: set before the new task can run
//! \param priority: larger numbers are more urgent
//! \param stack: smallest acceptable stack size in bytes
void spawn(Task*& task, const char* name, U32 priority, Entry entry, void* argument, size_t stack);

//! \brief first function of the task that models the world outside the processor, or nullptr if there is none
//!
//! That task exists from the start of the run. The kernel has a weak definition that returns nullptr. The host model
//! replaces it.
Entry environment();

void join(Task& task);        //!< Wait until the task has exited
U32 priority();               //!< Priority with which the calling task was started
void delay(Nanos duration);   //!< Wait until exactly this long after the call takes effect
Nanos now();                  //!< Current virtual time. Not a call of the model
Nanos charge();               //!< Draw the processor time of a step of an ordinary task
Random randomStream(U64 id);  //!< Generator that depends on the seed and on id, but not on the schedule

bool lock(Lock& lock);                     //!< \return false when the caller already owns the lock
bool unlock(Lock& lock);                   //!< \return false when the caller does not own the lock
bool wait(Object& condition, Lock& lock);  //!< \return false when the caller does not own the lock
void notify(Object& condition, bool all);  //!< Wake one or all tasks waiting for the condition

void observe(const void* data, size_t size);             //!< Add output of the deployment to the output hash
void expire(Nanos time);                                 //!< End the run as a failure if it is still going at this time
void onReport(const char* (*report)());                  //!< Text to append to the final line
[[noreturn]] void finish(int code, const char* reason);  //!< Print the final line and end the process

//! End the process because the simulator cannot be used like this. The trace remains without its last line.
[[noreturn]] void refuse(const char* message, const char* detail = "");

//! Exit codes of runs that the simulator itself ends
enum ExitCode { USAGE = 74, DEADLOCK = 75, TIME_LIMIT = 76, NO_PROGRESS = 77 };

}  // namespace Kernel
}  // namespace Simulated
}  // namespace Os

#endif  // OS_SIMULATED_KERNEL_HPP
