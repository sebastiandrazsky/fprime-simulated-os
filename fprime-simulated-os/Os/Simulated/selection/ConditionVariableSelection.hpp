// ======================================================================
// \title config/ConditionVariableSelection.hpp
// \brief selection of Simulated::Mutex::SimulatedConditionVariable as the Os::ConditionVariable implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/ConditionVariableSelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/ConditionVariableSelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_CONDITIONVARIABLESELECTION_HPP
#define CONFIG_CONDITIONVARIABLESELECTION_HPP

#include <config/MutexSelection.hpp>
#include <fprime-simulated-os/Os/Simulated/ConditionVariable.hpp>
#include <fprime-simulated-os/Os/Simulated/Mutex.hpp>
#include <type_traits>

namespace Os {
namespace Selected {
using ConditionVariable = Simulated::Mutex::SimulatedConditionVariable;
}  // namespace Selected
}  // namespace Os

// SimulatedConditionVariable::pend reads the handle of the mutex it is given as a SimulatedMutexHandle
static_assert(std::is_same<Os::Selected::Mutex, Os::Simulated::Mutex::SimulatedMutex>::value,
              "Os_ConditionVariable_Simulated requires the Os_Mutex_Simulated implementation of Os::Mutex");

#endif  // CONFIG_CONDITIONVARIABLESELECTION_HPP
