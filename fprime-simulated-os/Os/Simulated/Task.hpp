// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Task.hpp
// \brief definitions of simulated implementation of Os::Task
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_TASK_HPP
#define OS_SIMULATED_TASK_HPP
#include <Os/Interfaces/TaskInterface.hpp>
#include <fprime-simulated-os/Os/Simulated/Kernel.hpp>

namespace Os {
namespace Simulated {
namespace Task {

struct SimulatedTaskHandle : public TaskHandle {
    Kernel::Task* m_task = nullptr;
};

//! \brief implementation of Os::Task on top of the simulation kernel
class SimulatedTask : public TaskInterface {
  public:
    SimulatedTask() = default;
    ~SimulatedTask() override = default;
    SimulatedTask(const SimulatedTask& other) = delete;
    SimulatedTask& operator=(const SimulatedTask& other) = delete;

    void onStart() override;

    //! \brief start the task
    //!
    //! The priority is used as given, larger numbers are more urgent. As with Posix threads, a task started with
    //! TASK_PRIORITY_DEFAULT inherits the priority of its creator, and one started with
    //! Os::Posix::TASK_PRIORITY_NON_REALTIME runs below all other priorities. The CPU affinity is ignored.
    Status start(const Arguments& arguments) override;

    Status join() override;
    void suspend(SuspensionType suspensionType) override;  //!< Not supported, asserts
    void resume() override;                                //!< Not supported, asserts
    Status _delay(const Fw::TimeInterval& interval) override;
    TaskHandle* getHandle() override;
    bool isCooperative() override;

  private:
    SimulatedTaskHandle m_handle;
};

}  // namespace Task
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_TASK_HPP
