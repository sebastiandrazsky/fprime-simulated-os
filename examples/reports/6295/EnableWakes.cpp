// nasa/fprime#6295, the steps of the report: a message waits at a disabled priority, a task blocks in receive(), and
// the priority is enabled again without another message. The receiver must get the message. It sleeps until another
// message arrives.
//
// Reported failure: FAILED: the receiver sleeps
#include <atomic>
#include <cstdio>
#include "Fw/Types/String.hpp"
#include "Os/Generic/PriorityMemQueue.hpp"
#include "Os/Os.hpp"
#include "Os/Task.hpp"

using Os::Generic::PriorityMemQueue;
static constexpr FwQueuePriorityType PRIORITY = 1;
static PriorityMemQueue* queue = nullptr;
static std::atomic<bool> started{false};
static std::atomic<bool> received{false};

static void receiver(void*) {
    U8 message = 0;
    FwSizeType size = 0;
    FwQueuePriorityType priority = 0;
    started = true;
    (void)queue->receive(&message, sizeof(message), Os::QueueInterface::BLOCKING, size, priority);
    received = true;
}

int main() {
    Os::init();
    PriorityMemQueue::QueuePriorityConfig priorities[] = {{0, 1, 4}, {PRIORITY, 1, 4}};
    PriorityMemQueue::QueueConfig configuration = {1, 2, priorities};
    PriorityMemQueue::configure(&configuration, 1, false,
                                Fw::MemoryAllocation::MemoryAllocatorType::OS_GENERIC_PRIORITY_QUEUE);
    PriorityMemQueue instance;
    queue = &instance;
    const U8 message = 0x55;
    if ((instance.create(1, Fw::String("queue"), 4, 1) != Os::QueueInterface::OP_OK) ||
        (instance.send(&message, 1, PRIORITY, Os::QueueInterface::NONBLOCKING) != Os::QueueInterface::OP_OK)) {
        return 2;
    }
    instance.m_handle.disablePriority(PRIORITY);
    Os::Task task;
    (void)task.start(Os::Task::Arguments(Fw::String("receive"), receiver, nullptr, 10));
    while (!started) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
    }
    (void)Os::Task::delay(Fw::TimeInterval(0, 10000));
    instance.m_handle.enablePriority(PRIORITY);
    for (U32 i = 0; (i < 20) && !received; i++) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 100000));
    }
    const bool failed = !received;
    if (failed) {
        (void)::printf("FAILED: the receiver sleeps, %u message waits at an enabled priority\n",
                       static_cast<U32>(instance.getMessagesAvailable()));
        (void)instance.send(&message, 1, 0, Os::QueueInterface::NONBLOCKING);
    }
    (void)task.join();
    return failed ? 1 : 0;
}
