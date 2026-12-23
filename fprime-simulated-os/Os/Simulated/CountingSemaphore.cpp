// ======================================================================
// \title fprime-simulated-os/Os/Simulated/CountingSemaphore.cpp
// \brief simulated implementation of Os::CountingSemaphore
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <fprime-simulated-os/Os/Simulated/CountingSemaphore.hpp>
#include <limits>

namespace Os {
namespace Simulated {
namespace Semaphore {

using Kernel::Op;

SimulatedCountingSemaphore::SimulatedCountingSemaphore(U32 initial_count) {
    this->m_handle.m_count = initial_count;
}

SimulatedCountingSemaphore::Status SimulatedCountingSemaphore::take(Kernel::Nanos timeout) {
    Kernel::Nanos deadline = Kernel::FOREVER;
    for (bool first = true;; first = false) {  // another task may take the unit before the one that was woken runs
        Kernel::Call call(Op::TAKE, &this->m_handle.m_semaphore);
        if (this->m_handle.m_count > 0) {
            this->m_handle.m_count--;
            return Status::OP_OK;
        }
        if (first && (timeout != Kernel::FOREVER)) {
            deadline = Kernel::now() + timeout;
        }
        if (deadline <= Kernel::now()) {
            return Status::ERROR_TIMEOUT;
        }
        call.block(deadline);
    }
}

SimulatedCountingSemaphore::Status SimulatedCountingSemaphore::wait() {
    return this->take(Kernel::FOREVER);
}

SimulatedCountingSemaphore::Status SimulatedCountingSemaphore::waitTimeout(const Fw::TimeInterval& interval) {
    return this->take(interval.getSeconds() * Kernel::SECOND +
                      interval.getUSeconds() * static_cast<Kernel::Nanos>(1000));
}

SimulatedCountingSemaphore::Status SimulatedCountingSemaphore::tryWait() {
    return this->take(0);
}

SimulatedCountingSemaphore::Status SimulatedCountingSemaphore::post() {
    Kernel::Call call(Op::POST, &this->m_handle.m_semaphore);
    if (this->m_handle.m_count == std::numeric_limits<U32>::max()) {
        return Status::ERROR_OTHER;
    }
    this->m_handle.m_count++;
    (void)call.wake(this->m_handle.m_semaphore, false);
    return Status::OP_OK;
}

CountingSemaphoreHandle* SimulatedCountingSemaphore::getHandle() {
    return &this->m_handle;
}

}  // namespace Semaphore
}  // namespace Simulated
}  // namespace Os
