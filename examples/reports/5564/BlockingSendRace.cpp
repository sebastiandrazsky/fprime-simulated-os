// nasa/fprime#5564, PriorityMemQueue: a blocking send waits for space, and another task takes the free slot with
// non-blocking sends. The send then reports FULL. Its documentation allows that for contention that loses every
// attempt. Here one lost slot is enough.
//
// Reported failure: a blocking send returned FULL
#include <atomic>
#include <cstdio>
#include "Fw/Types/String.hpp"
#include "Os/Generic/PriorityMemQueue.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"

using Queue = Os::QueueInterface;
static constexpr U32 MESSAGES = 20;
static Os::Generic::PriorityMemQueue* queue = nullptr;
static std::atomic<bool> done(false);
static U32 refused = 0;  // read after the blocking sender has ended

static Queue::Status send(U8 sender, Queue::BlockingType type) {
    return queue->send(&sender, sizeof(sender), Os::Generic::Queue::DEFAULT_PRIORITY, type);
}

static void sendBlocking(void*) {
    for (U32 i = 0; i < MESSAGES; i++) {
        if (send(1, Queue::BlockingType::BLOCKING) == Queue::Status::FULL) {
            refused++;
        }
    }
    done = true;
}

static void sendNonBlocking(void*) {
    while (!done) {
        (void)send(2, Queue::BlockingType::NONBLOCKING);  // FULL is a proper answer here
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
    }
}

static void receive(void*) {
    while (!done) {
        U8 message = 0;
        FwSizeType size = 0;
        FwQueuePriorityType priority = 0;
        (void)Os::Task::delay(Fw::TimeInterval(0, 20000));
        (void)queue->receive(&message, sizeof(message), Queue::BlockingType::NONBLOCKING, size, priority);
    }
}

int main() {
    Os::init();
    static Os::Generic::PriorityMemQueue instance;
    queue = &instance;
    (void)queue->create(1, Fw::String("queue"), 2, sizeof(U8));

    // The receiver is the most urgent task, so that a sender that keeps trying cannot hold it back
    Os::Task blocking;
    Os::Task other;
    Os::Task receiver;
    (void)receiver.start(Os::Task::Arguments(Fw::String("receiver"), receive, nullptr, 30));
    (void)blocking.start(Os::Task::Arguments(Fw::String("blocking"), sendBlocking, nullptr, 20));
    (void)other.start(Os::Task::Arguments(Fw::String("other"), sendNonBlocking, nullptr, 25));
    (void)blocking.join();
    (void)other.join();
    (void)receiver.join();
    queue->teardown();
    if (refused != 0) {
        (void)std::printf("a blocking send returned FULL, %u of %u\n", static_cast<unsigned>(refused),
                          static_cast<unsigned>(MESSAGES));
        return 1;
    }
    return 0;
}
