// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Context.cpp
// \brief one stack of execution of the simulated operating system
// ======================================================================
#ifdef __APPLE__
#define _XOPEN_SOURCE 700  // for ucontext.h
#define _DARWIN_C_SOURCE
#endif
#include "fprime-simulated-os/Os/Simulated/Context.hpp"
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <Fw/Types/Assert.hpp>
#include <cerrno>
#include <cstdlib>
#include <cstring>

// macOS marks the ucontext functions as deprecated but offers no replacement
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

namespace Os {
namespace Simulated {

static constexpr size_t MINIMUM_STACK = 512 * 1024;  // host libraries need more than flight tasks ask for

// Sanitizers follow threads but not fibers, so threads are the default for them
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
static constexpr bool SANITIZED = true;
#elif defined(__has_feature)
static constexpr bool SANITIZED = __has_feature(address_sanitizer) || __has_feature(thread_sanitizer);
#else
static constexpr bool SANITIZED = false;
#endif

pthread_mutex_t Context::s_baton = PTHREAD_MUTEX_INITIALIZER;
Context* Context::s_next = nullptr;

bool Context::threads() {
    const char* const backend = ::getenv("SIM_BACKEND");
    static const bool threads = (backend != nullptr) ? (::strcmp(backend, "thread") == 0) : SANITIZED;
    return threads;
}

Context::Context(void (*entry)(void*), void* argument, size_t stack) : m_entry(entry), m_argument(argument) {
    m_thread = pthread_self();
    int status = pthread_cond_init(&m_wakeup, nullptr);
    FW_ASSERT(status == 0, status);
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    const size_t size = (((stack < MINIMUM_STACK) ? MINIMUM_STACK : stack) + page - 1) / page * page;
    if (!threads()) {
        ucontext_t* const fiber = new ucontext_t;
        m_fiber = fiber;
        status = getcontext(fiber);
        FW_ASSERT(status == 0, errno);
        if (entry != nullptr) {
            // The lowest page stays inaccessible, so that an overflow faults
            U8* const base = static_cast<U8*>(
                mmap(nullptr, size + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
            FW_ASSERT(base != MAP_FAILED, errno);
            status = mprotect(base, page, PROT_NONE);
            FW_ASSERT(status == 0, errno);
            fiber->uc_stack.ss_sp = base + page;
            fiber->uc_stack.ss_size = size;
            fiber->uc_link = nullptr;
            makecontext(fiber, &Context::enter, 0);
        }
    } else if (entry != nullptr) {
        pthread_attr_t attributes;
        status = pthread_attr_init(&attributes);
        FW_ASSERT(status == 0, status);
        status = pthread_attr_setstacksize(&attributes, size);
        FW_ASSERT(status == 0, status);
        status = pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
        FW_ASSERT(status == 0, status);
        status = pthread_create(&m_thread, &attributes, &Context::enterThread, this);
        FW_ASSERT(status == 0, status);
        (void)pthread_attr_destroy(&attributes);
    }
}

void Context::enter() {
    s_next->m_entry(s_next->m_argument);
}

void* Context::enterThread(void* argument) {
    Context& self = *static_cast<Context*>(argument);
    (void)pthread_mutex_lock(&s_baton);
    self.awaitTurn();
    (void)pthread_mutex_unlock(&s_baton);
    self.m_entry(self.m_argument);
    return nullptr;
}

void Context::awaitTurn() {
    while (!m_turn) {
        (void)pthread_cond_wait(&m_wakeup, &s_baton);
    }
    m_turn = false;
}

void Context::switchTo(Context& next, bool last) {
    if (!threads()) {
        s_next = &next;
        (void)swapcontext(static_cast<ucontext_t*>(m_fiber), static_cast<ucontext_t*>(next.m_fiber));
    } else {
        (void)pthread_mutex_lock(&s_baton);
        next.m_turn = true;
        (void)pthread_cond_signal(&next.m_wakeup);
        if (last) {
            (void)pthread_mutex_unlock(&s_baton);
            pthread_exit(nullptr);
        }
        this->awaitTurn();
        (void)pthread_mutex_unlock(&s_baton);
    }
}

bool Context::isCaller() const {
    return pthread_equal(m_thread, pthread_self()) != 0;
}

}  // namespace Simulated
}  // namespace Os
