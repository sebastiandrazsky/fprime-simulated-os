// ======================================================================
// \title fprime-simulated-os/Os/Simulated/File.hpp
// \brief definitions of simulated implementation of Os::File
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#ifndef OS_SIMULATED_FILE_HPP
#define OS_SIMULATED_FILE_HPP
#include <Os/Posix/File.hpp>
#include <fprime-simulated-os/Os/Simulated/Kernel.hpp>

namespace Os {
namespace Simulated {
namespace File {

//! \brief files of the host whose operations are calls of the execution model and can be made to fail
//!
//! A failed operation has no effect. Operations that need space report NO_SPACE, all others OTHER_ERROR.
class SimulatedFile : public Posix::File::PosixFile {
  public:
    Status open(const char* path, Mode mode, OverwriteType overwrite) override;
    Status preallocate(FwSizeType offset, FwSizeType length) override;
    Status flush() override;
    Status read(U8* buffer, FwSizeType& size, WaitType wait) override;
    Status write(const U8* buffer, FwSizeType& size, WaitType wait) override;

  private:
    Kernel::Object m_object;
    bool m_preallocating = false;  //!< PosixFile may preallocate with many writes, which count as one operation
};

}  // namespace File
}  // namespace Simulated
}  // namespace Os
#endif  // OS_SIMULATED_FILE_HPP
