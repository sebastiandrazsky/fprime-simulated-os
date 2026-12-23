// ======================================================================
// \title config/TaskSelection.hpp
// \brief selection of Simulated::Task::SimulatedTask as the Os::Task implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/TaskSelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/TaskSelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_TASKSELECTION_HPP
#define CONFIG_TASKSELECTION_HPP

#include <fprime-simulated-os/Os/Simulated/Task.hpp>

namespace Os {
namespace Selected {
using Task = Simulated::Task::SimulatedTask;
}  // namespace Selected
}  // namespace Os

#endif  // CONFIG_TASKSELECTION_HPP
