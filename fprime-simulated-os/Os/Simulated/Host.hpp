// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Host.hpp
// \brief model of the host outside the simulated operating system
//
// Deployments reach the host around the Os layer: Svc::PosixTime reads the host clock, Drv::TcpClient calls the socket
// functions and Os::FileSystem asks for free space. Host.cpp defines those host functions in the executable, which
// supplies them to unmodified sources. If SIM_SCRIPT names a script, a ground station that follows it is at the other
// end of the only network link. The script and the faults that it can cause are described in docs/sdd.md.
// ======================================================================
#ifndef OS_SIMULATED_HOST_HPP
#define OS_SIMULATED_HOST_HPP

#include <Fw/FPrimeBasicTypes.hpp>

namespace Os {
namespace Simulated {
namespace Host {

static constexpr U64 EPOCH = 1767225600;  //!< Wall clock at the start of a run: 2026-01-01T00:00:00Z

//! \brief make the linker include the functions of this module
//!
//! Has no effect at run time. Without a reference to this module the order of the libraries would decide whether the
//! host functions are taken from here or from the C library.
void use();

//! \return true when the script makes the calling file operation fail
bool fileFault();

}  // namespace Host
}  // namespace Simulated
}  // namespace Os

#endif  // OS_SIMULATED_HOST_HPP
