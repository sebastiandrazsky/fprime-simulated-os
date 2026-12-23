// ======================================================================
// \title config/DirectorySelection.hpp
// \brief selection of Simulated::Directory::SimulatedDirectory as the Os::Directory implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/DirectorySelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/DirectorySelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_DIRECTORYSELECTION_HPP
#define CONFIG_DIRECTORYSELECTION_HPP

#include <fprime-simulated-os/Os/Simulated/Directory.hpp>

namespace Os {
namespace Selected {
using Directory = Simulated::Directory::SimulatedDirectory;
}  // namespace Selected
}  // namespace Os

#endif  // CONFIG_DIRECTORYSELECTION_HPP
