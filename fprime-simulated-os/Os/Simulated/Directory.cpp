// ======================================================================
// \title fprime-simulated-os/Os/Simulated/Directory.cpp
// \brief simulated implementation of Os::Directory
//
// Derived from the Os implementations of F Prime (https://github.com/nasa/fprime) and changed for this library.
// ======================================================================
#include <Fw/Types/Assert.hpp>
#include <Fw/Types/StringUtils.hpp>
#include <algorithm>
#include <climits>
#include <fprime-simulated-os/Os/Simulated/Directory.hpp>

namespace Os {
namespace Simulated {
namespace Directory {

SimulatedDirectory::Status SimulatedDirectory::open(const char* path, OpenMode mode) {
    const Status status = PosixDirectory::open(path, mode);
    return (status == Status::OP_OK) ? this->list() : status;
}

SimulatedDirectory::Status SimulatedDirectory::rewind() {
    const Status status = PosixDirectory::rewind();
    return (status == Status::OP_OK) ? this->list() : status;
}

SimulatedDirectory::Status SimulatedDirectory::read(char* fileNameBuffer, FwSizeType buffSize) {
    FW_ASSERT(fileNameBuffer != nullptr);
    if (this->m_names.empty()) {
        return Status::NO_MORE_FILES;
    }
    (void)Fw::StringUtils::string_copy(fileNameBuffer, this->m_names.back().c_str(), buffSize);
    this->m_names.pop_back();
    return Status::OP_OK;
}

SimulatedDirectory::Status SimulatedDirectory::list() {
    char name[NAME_MAX + 1];
    Status status = Status::OP_OK;
    this->m_names.clear();
    while ((status = PosixDirectory::read(name, sizeof(name))) == Status::OP_OK) {
        this->m_names.emplace_back(name);
    }
    std::sort(this->m_names.rbegin(), this->m_names.rend());
    return (status == Status::NO_MORE_FILES) ? Status::OP_OK : status;
}

}  // namespace Directory
}  // namespace Simulated
}  // namespace Os
