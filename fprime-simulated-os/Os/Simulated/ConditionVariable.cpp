// ======================================================================
// \title fprime-simulated-os/Os/Simulated/ConditionVariable.cpp
// \brief simulated implementation of Os::ConditionVariable
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <Fw/Types/Assert.hpp>
#include <fprime-simulated-os/Os/Simulated/ConditionVariable.hpp>
#include <fprime-simulated-os/Os/Simulated/Mutex.hpp>

namespace Os {
namespace Simulated {
namespace Mutex {

SimulatedConditionVariable::Status SimulatedConditionVariable::pend(Os::Mutex& mutex) {
    // Mutex and condition variable are selected as a pair, so the handle is a SimulatedMutexHandle
    SimulatedMutexHandle* const handle = static_cast<SimulatedMutexHandle*>(mutex.getHandle());
    FW_ASSERT(handle != nullptr);
    return Kernel::wait(this->m_handle.m_condition, handle->m_lock) ? Status::OP_OK : Status::ERROR_MUTEX_NOT_HELD;
}

void SimulatedConditionVariable::notify() {
    Kernel::notify(this->m_handle.m_condition, false);
}

void SimulatedConditionVariable::notifyAll() {
    Kernel::notify(this->m_handle.m_condition, true);
}

ConditionVariableHandle* SimulatedConditionVariable::getHandle() {
    return &this->m_handle;
}

}  // namespace Mutex
}  // namespace Simulated
}  // namespace Os
