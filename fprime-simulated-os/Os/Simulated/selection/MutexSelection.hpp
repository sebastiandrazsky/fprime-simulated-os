// ======================================================================
// \title config/MutexSelection.hpp
// \brief selection of Simulated::Mutex::SimulatedMutex as the Os::Mutex implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/MutexSelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/MutexSelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_MUTEXSELECTION_HPP
#define CONFIG_MUTEXSELECTION_HPP

#include <fprime-simulated-os/Os/Simulated/Mutex.hpp>

namespace Os {
namespace Selected {
using Mutex = Simulated::Mutex::SimulatedMutex;
}  // namespace Selected
}  // namespace Os

#endif  // CONFIG_MUTEXSELECTION_HPP
