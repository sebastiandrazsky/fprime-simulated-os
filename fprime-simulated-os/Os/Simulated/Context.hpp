// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Context.hpp
// \brief one stack of execution of the simulated operating system
//
// Exactly one context runs at a time and names the one that runs next. Contexts are fibers of the calling thread or,
// with SIM_BACKEND=thread, threads passing a baton. Both execute the same schedule: fibers are faster, threads can be
// inspected with a debugger and with the thread sanitizer.
// ======================================================================
#ifndef OS_SIMULATED_CONTEXT_HPP
#define OS_SIMULATED_CONTEXT_HPP

#include <pthread.h>
#include <cstddef>

namespace Os {
namespace Simulated {

class Context {
  public:
    //! \brief create a context that will run entry(argument), which must not return
    //!
    //! With a null entry this is the context of the calling thread.
    Context(void (*entry)(void*), void* argument, size_t stack);
    ~Context() = delete;  //!< Contexts live until the process ends
    Context(const Context& other) = delete;
    Context& operator=(const Context& other) = delete;

    //! \brief run another context. Returns when this one is switched to again
    //! \param last: this context will never run again
    void switchTo(Context& next, bool last);

    //! \return true if the calling thread is the one that executes this context
    bool isCaller() const;

  private:
    static void enter();                      //!< First function on the stack of a fiber
    static void* enterThread(void* context);  //!< First function of a thread
    void awaitTurn();                         //!< Wait for the baton. Called and returns with s_baton locked

    static bool threads();  //!< Selected back end

    static pthread_mutex_t s_baton;  //!< Guards m_turn of all contexts
    static Context* s_next;          //!< Fiber being switched to

    void (*m_entry)(void*);
    void* m_argument;
    void* m_fiber = nullptr;  //!< ucontext_t of a fiber
    pthread_t m_thread;
    pthread_cond_t m_wakeup;
    bool m_turn = false;
};

}  // namespace Simulated
}  // namespace Os

#endif  // OS_SIMULATED_CONTEXT_HPP
