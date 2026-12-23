// ======================================================================
// \title fprime-simulated-os/Os/Simulated/File.cpp
// \brief simulated implementation of Os::File
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <fprime-simulated-os/Os/Simulated/File.hpp>
#include <fprime-simulated-os/Os/Simulated/Host.hpp>

namespace Os {
namespace Simulated {
namespace File {

using Kernel::Op;

SimulatedFile::Status SimulatedFile::open(const char* path, Mode mode, OverwriteType overwrite) {
    Kernel::Call call(Op::FILE, &this->m_object);
    call.waitForDevice();
    return Host::fileFault() ? Status::OTHER_ERROR : PosixFile::open(path, mode, overwrite);
}

SimulatedFile::Status SimulatedFile::preallocate(FwSizeType offset, FwSizeType length) {
    Kernel::Call call(Op::FILE, &this->m_object);
    call.waitForDevice();
    if (Host::fileFault()) {
        return Status::NO_SPACE;
    }
    this->m_preallocating = true;
    const Status status = PosixFile::preallocate(offset, length);
    this->m_preallocating = false;
    return status;
}

SimulatedFile::Status SimulatedFile::flush() {
    Kernel::Call call(Op::FILE, &this->m_object);
    call.waitForDevice();
    return Host::fileFault() ? Status::OTHER_ERROR : PosixFile::flush();
}

SimulatedFile::Status SimulatedFile::read(U8* buffer, FwSizeType& size, WaitType wait) {
    Kernel::Call call(Op::FILE, &this->m_object);
    call.waitForDevice();
    if (Host::fileFault()) {
        size = 0;
        return Status::OTHER_ERROR;
    }
    return PosixFile::read(buffer, size, wait);
}

SimulatedFile::Status SimulatedFile::write(const U8* buffer, FwSizeType& size, WaitType wait) {
    if (this->m_preallocating) {
        return PosixFile::write(buffer, size, wait);
    }
    Kernel::Call call(Op::FILE, &this->m_object);
    call.waitForDevice();
    if (Host::fileFault()) {
        size = 0;
        return Status::NO_SPACE;
    }
    const Status status = PosixFile::write(buffer, size, wait);
    Kernel::observe(buffer, static_cast<size_t>(size));
    return status;
}

}  // namespace File
}  // namespace Simulated
}  // namespace Os
