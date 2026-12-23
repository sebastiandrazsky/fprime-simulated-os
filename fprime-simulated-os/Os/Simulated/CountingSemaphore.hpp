// ======================================================================
// \title fprime-simulated-os/Os/Simulated/CountingSemaphore.hpp
// \brief definitions of simulated implementation of Os::CountingSemaphore
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_COUNTINGSEMAPHORE_HPP
#define OS_SIMULATED_COUNTINGSEMAPHORE_HPP
#include <Os/Interfaces/CountingSemaphoreInterface.hpp>
#include <fprime-simulated-os/Os/Simulated/Kernel.hpp>

namespace Os {
namespace Simulated {
namespace Semaphore {

struct SimulatedCountingSemaphoreHandle : public CountingSemaphoreHandle {
    Kernel::Object m_semaphore;
    U32 m_count = 0;
};

//! \brief implementation of Os::CountingSemaphore on top of the simulation kernel
class SimulatedCountingSemaphore : public CountingSemaphoreInterface {
  public:
    explicit SimulatedCountingSemaphore(U32 initial_count);
    ~SimulatedCountingSemaphore() override = default;
    SimulatedCountingSemaphore(const SimulatedCountingSemaphore& other) = delete;
    CountingSemaphoreInterface& operator=(const CountingSemaphoreInterface& other) = delete;

    Status wait() override;
    Status waitTimeout(const Fw::TimeInterval& interval) override;
    Status tryWait() override;
    Status post() override;
    CountingSemaphoreHandle* getHandle() override;

  private:
    //! Take the semaphore, waiting for at most the given time
    Status take(Kernel::Nanos timeout);

    SimulatedCountingSemaphoreHandle m_handle;
};

}  // namespace Semaphore
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_COUNTINGSEMAPHORE_HPP
