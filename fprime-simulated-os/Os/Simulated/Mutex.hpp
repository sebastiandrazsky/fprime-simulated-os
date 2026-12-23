// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Mutex.hpp
// \brief definitions of simulated implementation of Os::Mutex
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_MUTEX_HPP
#define OS_SIMULATED_MUTEX_HPP
#include <Os/Interfaces/MutexInterface.hpp>
#include <fprime-simulated-os/Os/Simulated/Kernel.hpp>

namespace Os {
namespace Simulated {
namespace Mutex {

struct SimulatedMutexHandle : public MutexHandle {
    Kernel::Lock m_lock;
};

//! \brief implementation of Os::Mutex on top of the simulation kernel
//!
//! Reports errors like PosixMutex. As there, the owner is as urgent as the most urgent task that waits for it.
class SimulatedMutex : public MutexInterface {
  public:
    SimulatedMutex() = default;
    ~SimulatedMutex() override;  //!< Asserts that no task owns the mutex

    MutexHandle* getHandle() override;
    Status take() override;     //!< \return ERROR_DEADLOCK when the caller already owns the mutex
    Status release() override;  //!< \return ERROR_OTHER when the caller does not own the mutex

  private:
    SimulatedMutexHandle m_handle;
};

}  // namespace Mutex
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_MUTEX_HPP
