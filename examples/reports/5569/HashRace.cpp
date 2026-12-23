// nasa/fprime#5569: one task appends a record to a log file while another creates the checksum of that file. The
// growing file must not end the program.
//
// Reported failure: /Os/ValidateFileCommon\.cpp:51
#include <cstdio>
#include "Fw/Types/String.hpp"
#include "Os/File.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"
#include "Os/ValidateFile.hpp"

static U8 data[64 * 1024];

static bool append(FwSizeType length) {
    Os::File file;
    FwSizeType written = length;
    const bool good =
        file.open("log", Os::File::OPEN_APPEND) == Os::File::OP_OK && file.write(data, written) == Os::File::OP_OK;
    file.close();
    return good && written == length;
}

static void record(void* good) {
    (void)Os::Task::delay(Fw::TimeInterval(0, 200));
    *static_cast<bool*>(good) = append(1024);
}

int main() {
    Os::init();
    bool good = append(sizeof(data));
    bool recorded = false;
    Os::Task task;
    good = task.start(Os::Task::Arguments(Fw::String("record"), record, &recorded, 20)) == Os::Task::OP_OK && good;
    const Os::ValidateFile::Status status = Os::ValidateFile::createValidation("log", "log.CRC32");
    (void)task.join();
    if (!good || !recorded ||
        (status != Os::ValidateFile::VALIDATION_OK && status != Os::ValidateFile::FILE_BAD_SIZE)) {
        (void)std::printf("unexpected: good %d recorded %d status %d\n", good, recorded, static_cast<int>(status));
        return 1;
    }
    return 0;
}
