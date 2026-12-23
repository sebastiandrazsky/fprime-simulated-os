// nasa/fprime#3888: the ground station closes the connection and is there again at once, while a task sends every 10
// ms. The read task notices the loss and connects again. The assertion of the issue ends the program.
//
// Reported failure: (?s)Failed to recv.*/Drv/Ip/IpSocket\.cpp:
//
// In simulated runs ground.script describes the ground station. The simulated host has no server sockets, so bind fails
// there.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <csignal>
#include "Drv/TcpClient/TcpClientComponentImpl.hpp"
#include "Fw/Types/String.hpp"
#include "Os/Os.hpp"

static Drv::TcpClientComponentImpl* client = nullptr;
static int server = -1;
static U8 memory[1024];

static Fw::Buffer allocate(Fw::PassiveComponentBase*, FwIndexType, FwSizeType size) {
    return Fw::Buffer(memory, size);
}

static void receive(Fw::PassiveComponentBase*, FwIndexType, Fw::Buffer&, const Drv::ByteStreamStatus&) {}

static void send(void*) {
    static const U8 data[64] = {};
    for (int i = 0; i < 300; i++) {
        (void)client->send(data, sizeof(data));
        (void)Os::Task::delay(Fw::TimeInterval(0, 10000));
    }
}

static void ground(void*) {  // for real threads: what ground.script says
    for (int i = 0; i < 5; i++) {
        const int connection = ::accept(server, nullptr, nullptr);
        (void)Os::Task::delay(Fw::TimeInterval(0, 500000));
        (void)::close(connection);
    }
}

int main() {
    Os::init();
    server = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(50000);  // the simulated host ignores it
    sockaddr_in any = address;
    any.sin_port = 0;
    Os::Task* const groundTask = new Os::Task;  // never deleted: it may still wait for a connection at the end
    if ((::bind(server, reinterpret_cast<sockaddr*>(&any), size) == 0) && (::listen(server, 16) == 0)) {
        (void)::getsockname(server, reinterpret_cast<sockaddr*>(&address), &size);
        (void)::signal(SIGABRT, [](int) { ::_exit(134); });  // no crash report of the host for each failure
        (void)groundTask->start(Os::Task::Arguments(Fw::String("ground"), ground, nullptr, 30));
    }
    static Drv::TcpClientComponentImpl component("client");
    static Fw::InputBufferGetPort allocatePort;
    static Drv::InputByteStreamDataPort receivePort;
    client = &component;
    component.init(0);
    allocatePort.init();
    allocatePort.addCallComp(&component, allocate);
    component.set_allocate_OutputPort(0, &allocatePort);
    receivePort.init();
    receivePort.addCallComp(&component, receive);
    component.set_recv_OutputPort(0, &receivePort);
    (void)component.configure("127.0.0.1", ntohs(address.sin_port));
    component.start(Fw::String("read"), 10);
    Os::Task sender;
    (void)sender.start(Os::Task::Arguments(Fw::String("send"), send, nullptr, 20));
    (void)sender.join();
    component.stop();
    (void)component.join();
    return 0;
}
