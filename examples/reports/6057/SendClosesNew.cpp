// nasa/fprime#6057, review comment r4147985367: a send fails, its task is kept from the processor by more urgent work,
// the read and the reconnect task meanwhile establish a new connection, and then the close() of the failed send closes
// that one. The peer loses the first connection only, so the client must end with exactly two connections, the second
// open. The priorities 16, 20 and 30 are in the range of macOS, so that real threads get the same order.
//
// Reported failure: FAILED: the new connection was closed
//
// In simulated runs ground.script describes the peer. For real threads a server in a process of its own does the same.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <cstdio>
#include "Drv/Ip/SocketComponentHelper.hpp"
#include "Drv/Ip/TcpClientSocket.hpp"
#include "Fw/Types/String.hpp"
#include "Os/CountingSemaphore.hpp"
#include "Os/Os.hpp"
#include "Os/RawTime.hpp"

static constexpr FwSizeType LOADS = 3;  // enough for three cores

class Client : public Drv::SocketComponentHelper {
  public:
    Drv::TcpClientSocket m_socket;
    std::atomic<U32> m_connections{0};
    Os::CountingSemaphore m_lost{0};

  private:
    Drv::IpSocket& getSocketHandler() override { return m_socket; }
    Fw::Buffer getBuffer() override { return Fw::Buffer(m_data, sizeof(m_data)); }
    void connected() override { m_connections++; }
    void sendBuffer(Fw::Buffer, Drv::SocketIpStatus status) override {
        for (FwSizeType i = 0; (status != Drv::SOCK_SUCCESS) && (i < LOADS); i++) {
            (void)m_lost.post();
        }
    }
    U8 m_data[64];
};
static Client& client = *new Client;  // never destroyed, because tasks still run at the end

// Work that the loss of the link causes, more urgent than sending: 100 ms of processor time
static void load(void*) {
    Os::RawTime start, now;
    U32 elapsed = 0;
    (void)client.m_lost.wait();
    (void)start.now();
    while (elapsed < 100000) {
        (void)now.now();
        (void)now.getDiffUsec(start, elapsed);
    }
}

static void transmit(void*) {
    const U8 byte = 0x55;
    for (U32 i = 0; (i < 1000) && (client.send(&byte, 1) == Drv::SOCK_SUCCESS); i++) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
    }
}

static U16 startServer() {
    const int server = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(server, reinterpret_cast<sockaddr*>(&address), size) != 0) {
        (void)::close(server);
        return 1;  // the simulated host has no server sockets, and its script ignores the port
    }
    (void)::listen(server, 5);
    (void)::getsockname(server, reinterpret_cast<sockaddr*>(&address), &size);
    if (::fork() == 0) {
        (void)::close(1);
        (void)::close(2);
        (void)::alarm(60);
        const int first = ::accept(server, nullptr, nullptr);
        for (U8 byte = 0, i = 0; (i < 50) && (::recv(first, &byte, 1, 0) == 1); i++) {
        }
        const linger reset{1, 0};
        (void)::setsockopt(first, SOL_SOCKET, SO_LINGER, &reset, sizeof(reset));
        (void)::close(first);
        const int second = ::accept(server, nullptr, nullptr);
        for (U8 byte = 0; ::recv(second, &byte, 1, 0) > 0;) {
        }
        ::_exit(0);
    }
    (void)::close(server);
    return ntohs(address.sin_port);
}

int main() {
    const U16 port = startServer();
    Os::init();
    (void)client.m_socket.configure("127.0.0.1", port, 1, 0);
    Os::Task* const tasks = new Os::Task[LOADS + 1];
    for (FwSizeType i = 0; i < LOADS; i++) {
        (void)tasks[i].start(Os::Task::Arguments(Fw::String("load"), load, nullptr, 20));
    }
    client.start(Fw::String("read"), 30, Os::Task::TASK_DEFAULT, Os::Task::TASK_DEFAULT, 30);
    while (!client.isOpened()) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
    }
    (void)tasks[LOADS].start(Os::Task::Arguments(Fw::String("send"), transmit, nullptr, 16));
    (void)tasks[LOADS].join();
    (void)Os::Task::delay(Fw::TimeInterval(1, 0));
    const U32 connections = client.m_connections;
    if ((connections < 2) || ((connections == 2) && client.isOpened())) {
        return (connections == 2) ? 0 : 2;
    }
    (void)::printf("FAILED: the new connection was closed, connections=%u open=%d\n", connections, client.isOpened());
    return 1;
}
