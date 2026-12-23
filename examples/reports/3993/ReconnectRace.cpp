// nasa/fprime#3993: the read task and a task that sends both open the connection when there is none. The ground station
// accepts every connection and never loses one, so no send has a reason to fail.
//
// Reported failure: failed with status -8 on a link that lost nothing
//
// The simulated host accepts connections by itself and has no server sockets, so bind fails there.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include "Drv/TcpClient/TcpClientComponentImpl.hpp"
#include "Fw/Types/String.hpp"
#include "Os/Os.hpp"

static Drv::TcpClientComponentImpl* client = nullptr;
static U8 memory[1024];

static Fw::Buffer allocate(Fw::PassiveComponentBase*, FwIndexType, FwSizeType size) {
    return Fw::Buffer(memory, size);
}

static void receive(Fw::PassiveComponentBase*, FwIndexType, Fw::Buffer&, const Drv::ByteStreamStatus&) {}

static void send(void*) {
    static const U8 data[64] = {};
    for (int i = 0; i < 20; i++) {
        const Drv::SocketIpStatus status = client->send(data, sizeof(data));
        if (status != Drv::SOCK_SUCCESS) {
            (void)::fprintf(stderr, "send %d failed with status %d on a link that lost nothing\n", i,
                            static_cast<int>(status));
            ::abort();
        }
        (void)Os::Task::delay(Fw::TimeInterval(0, 10000));
    }
}

int main() {
    Os::init();
    const int server = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(50000);  // the simulated host ignores it
    sockaddr_in any = address;
    any.sin_port = 0;
    if ((::bind(server, reinterpret_cast<sockaddr*>(&any), size) == 0) && (::listen(server, 16) == 0)) {
        (void)::getsockname(server, reinterpret_cast<sockaddr*>(&address), &size);
        (void)::signal(SIGABRT, [](int) { ::_exit(134); });  // no crash report of the host for each failure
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
