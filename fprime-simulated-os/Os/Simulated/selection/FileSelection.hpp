// ======================================================================
// \title config/FileSelection.hpp
// \brief selection of Simulated::File::SimulatedFile as the Os::File implementation
//
// Supplied as one of the CONFIGURATION_HEADERS of the implementation module: the build system places this file at
// config/FileSelection.hpp when that implementation is chosen, as it is with FPRIME_USE_SIMULATED_OS.
// Derived from Os/Posix/selection/FileSelection.hpp of F Prime and changed for this library.
// ======================================================================
#ifndef CONFIG_FILESELECTION_HPP
#define CONFIG_FILESELECTION_HPP

#include <fprime-simulated-os/Os/Simulated/File.hpp>

namespace Os {
namespace Selected {
using File = Simulated::File::SimulatedFile;
}  // namespace Selected
}  // namespace Os

#endif  // CONFIG_FILESELECTION_HPP
