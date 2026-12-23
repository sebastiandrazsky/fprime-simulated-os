// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Mutex.cpp
// \brief simulated implementation of Os::Mutex
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <Fw/Types/Assert.hpp>
#include <fprime-simulated-os/Os/Simulated/Mutex.hpp>

namespace Os {
namespace Simulated {
namespace Mutex {

SimulatedMutex::~SimulatedMutex() {
    FW_ASSERT(this->m_handle.m_lock.owner == nullptr);
}

SimulatedMutex::Status SimulatedMutex::take() {
    return Kernel::lock(this->m_handle.m_lock) ? Status::OP_OK : Status::ERROR_DEADLOCK;
}

SimulatedMutex::Status SimulatedMutex::release() {
    return Kernel::unlock(this->m_handle.m_lock) ? Status::OP_OK : Status::ERROR_OTHER;
}

MutexHandle* SimulatedMutex::getHandle() {
    return &this->m_handle;
}

}  // namespace Mutex
}  // namespace Simulated
}  // namespace Os
