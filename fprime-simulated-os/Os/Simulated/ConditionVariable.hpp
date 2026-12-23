// ======================================================================
// \title fprime-simulated-os/Os/Simulated/ConditionVariable.hpp
// \brief definitions of simulated implementation of Os::ConditionVariable
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_CONDITIONVARIABLE_HPP
#define OS_SIMULATED_CONDITIONVARIABLE_HPP
#include <Os/Interfaces/ConditionVariableInterface.hpp>
#include <fprime-simulated-os/Os/Simulated/Kernel.hpp>

namespace Os {
namespace Simulated {
namespace Mutex {

struct SimulatedConditionVariableHandle : public ConditionVariableHandle {
    Kernel::Object m_condition;
};

//! \brief implementation of Os::ConditionVariable on top of the simulation kernel
class SimulatedConditionVariable : public ConditionVariableInterface {
  public:
    SimulatedConditionVariable() = default;
    ~SimulatedConditionVariable() override = default;
    ConditionVariableInterface& operator=(const ConditionVariableInterface& other) override = delete;

    //! \brief wait for a notification
    //! \param mutex: must be a mutex of this implementation, owned by the caller
    Status pend(Os::Mutex& mutex) override;
    void notify() override;
    void notifyAll() override;
    ConditionVariableHandle* getHandle() override;

  private:
    SimulatedConditionVariableHandle m_handle;
};

}  // namespace Mutex
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_CONDITIONVARIABLE_HPP
