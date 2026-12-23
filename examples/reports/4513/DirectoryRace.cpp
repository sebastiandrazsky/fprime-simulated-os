// nasa/fprime#4513, the file system race that a static analysis reported: one task opens a directory and has it created
// if it is missing, another task removes it. A directory that was created or found must not be reported as missing.
//
// Reported failure: CREATE_IF_MISSING answered DOESNT_EXIST
#include <cstdio>
#include "Fw/Types/String.hpp"
#include "Os/Directory.hpp"
#include "Os/FileSystem.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"

static constexpr U32 ROUNDS = 100;

static void remove(void*) {
    for (U32 i = 0; i < ROUNDS; i++) {
        (void)Os::FileSystem::removeDirectory("products");
        (void)Os::Task::delay(Fw::TimeInterval(0, 20));
    }
}

int main() {
    Os::init();
    Os::Task task;
    (void)task.start(Os::Task::Arguments(Fw::String("remove"), remove, nullptr, 20));
    U32 missing = 0;
    for (U32 i = 0; i < ROUNDS; i++) {
        Os::Directory directory;
        const Os::Directory::Status status = directory.open("products", Os::Directory::OpenMode::CREATE_IF_MISSING);
        missing += (status == Os::Directory::DOESNT_EXIST) ? 1 : 0;
        directory.close();
        (void)Os::Task::delay(Fw::TimeInterval(0, 20));
    }
    (void)task.join();
    if (missing > 0) {
        (void)std::printf("CREATE_IF_MISSING answered DOESNT_EXIST %u times\n", static_cast<unsigned>(missing));
        return 1;
    }
    return 0;
}
