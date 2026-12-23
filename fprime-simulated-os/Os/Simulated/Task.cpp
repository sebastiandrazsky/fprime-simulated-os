// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Task.cpp
// \brief simulated implementation of Os::Task
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <Fw/Types/Assert.hpp>
#include <Os/Posix/Models/FppConstantsAc.hpp>
#include <algorithm>
#include <fprime-simulated-os/Os/Simulated/Host.hpp>
#include <fprime-simulated-os/Os/Simulated/Task.hpp>
#include <limits>

namespace Os {
namespace Simulated {
namespace Task {

static_assert(std::numeric_limits<FwTaskPriorityType>::max() < Kernel::ENVIRONMENT,
              "tasks must be less urgent than the environment");

void SimulatedTask::onStart() {}

SimulatedTask::Status SimulatedTask::start(const Arguments& arguments) {
    FW_ASSERT(arguments.m_routine != nullptr);
    Host::use();
    U32 priority = std::max(static_cast<U32>(arguments.m_priority), 1U);  // 0 is not a real-time priority
    if (arguments.m_priority == TASK_PRIORITY_DEFAULT) {
        priority = Kernel::priority();
    } else if (arguments.m_priority == static_cast<FwTaskPriorityType>(Posix::TASK_PRIORITY_NON_REALTIME)) {
        priority = 0;
    }
    const size_t stack = (arguments.m_stackSize == TASK_DEFAULT) ? 0 : static_cast<size_t>(arguments.m_stackSize);
    Kernel::spawn(this->m_handle.m_task, arguments.m_name.toChar(), priority, arguments.m_routine,
                  arguments.m_routine_argument, stack);
    return Status::OP_OK;
}

SimulatedTask::Status SimulatedTask::join() {
    if (this->m_handle.m_task == nullptr) {
        return Status::INVALID_HANDLE;
    }
    Kernel::join(*this->m_handle.m_task);
    return Status::OP_OK;
}

void SimulatedTask::suspend(SuspensionType suspensionType) {
    FW_ASSERT(false);
}

void SimulatedTask::resume() {
    FW_ASSERT(false);
}

SimulatedTask::Status SimulatedTask::_delay(const Fw::TimeInterval& interval) {
    Kernel::delay(interval.getSeconds() * Kernel::SECOND + interval.getUSeconds() * static_cast<Kernel::Nanos>(1000));
    return Status::OP_OK;
}

TaskHandle* SimulatedTask::getHandle() {
    return &this->m_handle;
}

bool SimulatedTask::isCooperative() {
    return false;
}

}  // namespace Task
}  // namespace Simulated
}  // namespace Os
