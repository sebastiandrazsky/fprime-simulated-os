// ======================================================================
// \title config/CountingSemaphoreSelection.hpp
// \brief selection of Simulated::Semaphore::SimulatedCountingSemaphore as the Os::CountingSemaphore implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/CountingSemaphoreSelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/CountingSemaphoreSelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_COUNTINGSEMAPHORESELECTION_HPP
#define CONFIG_COUNTINGSEMAPHORESELECTION_HPP

#include <fprime-simulated-os/Os/Simulated/CountingSemaphore.hpp>

namespace Os {
namespace Selected {
using CountingSemaphore = Simulated::Semaphore::SimulatedCountingSemaphore;
}  // namespace Selected
}  // namespace Os

#endif  // CONFIG_COUNTINGSEMAPHORESELECTION_HPP
