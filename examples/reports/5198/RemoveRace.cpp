// nasa/fprime#5198, from a review comment: FileWorker is asked to read a file, and another task removes that file at
// about the same time. The missing file must not end the program.
//
// Reported failure: /Svc/FileWorker/FileWorker\.cpp:65
#include <cstdio>
#include "Fw/Buffer/Buffer.hpp"
#include "Fw/Types/String.hpp"
#include "Os/File.hpp"
#include "Os/FileSystem.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"
#include "Svc/FileWorker/FileWorker.hpp"
#include "Utils/CRCChecker.hpp"

static U8 data[64 * 1024];
static U32 answers = 0;

static void done(Fw::PassiveComponentBase*, FwIndexType, U32, FwSizeType) {
    answers++;
}

int main() {
    Os::init();
    Os::File file;
    FwSizeType size = sizeof(data);
    bool good = file.open("data", Os::File::OPEN_WRITE) == Os::File::OP_OK && file.write(data, size) == Os::File::OP_OK;
    file.close();
    good = good && Utils::create_checksum_file("data") == Utils::PASSED_FILE_CRC_WRITE;

    static Svc::FileWorker worker("worker");
    static Svc::InputSignalDonePort answer;
    worker.init(5, 0);
    answer.init();
    answer.addCallComp(&worker, done);
    worker.set_readDoneOut_OutputPort(0, &answer);
    worker.start(10);

    Fw::Buffer buffer(data, sizeof(data));
    worker.get_readIn_InputPort(0)->invoke(Fw::String("data"), buffer);
    (void)Os::Task::delay(Fw::TimeInterval(0, 200));
    good = Os::FileSystem::removeFile("data") == Os::FileSystem::OP_OK && good;
    worker.exit();
    (void)worker.join();
    if (!good || answers != 1) {
        (void)std::printf("unexpected: good %d answers %u\n", good, static_cast<unsigned>(answers));
        return 1;
    }
    return 0;
}
