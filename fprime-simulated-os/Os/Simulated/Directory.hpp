// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Directory.hpp
// \brief definitions of simulated implementation of Os::Directory
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_DIRECTORY_HPP
#define OS_SIMULATED_DIRECTORY_HPP
#include <Os/Posix/Directory.hpp>
#include <string>
#include <vector>

namespace Os {
namespace Simulated {
namespace Directory {

//! \brief directories of the host, read in the order of the names
//!
//! The order in which a host lists a directory depends on its file system, and a run must not.
class SimulatedDirectory : public Posix::Directory::PosixDirectory {
  public:
    Status open(const char* path, OpenMode mode) override;
    Status rewind() override;
    Status read(char* fileNameBuffer, FwSizeType buffSize) override;

  private:
    //! Read all names from the host
    Status list();

    std::vector<std::string> m_names;  //!< Names that have not been read. The next one is the last.
};

}  // namespace Directory
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_DIRECTORY_HPP
