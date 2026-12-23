// nasa/fprime#5435, "Future work": one task closes the descriptor that the read task has copied and is about to use in
// recv, and the number is reused. A client has two links. When a send on the primary link fails, the sending task opens
// the backup link. The peer sends 0x11 to the first connection and, much later, 0x22 to the second. The primary link is
// closed then and must not deliver 0x22.
//
// Reported failure: FAILED: the primary link delivered
//
// In simulated runs ground.script describes the peer. For real threads a server in a process of its own does the same.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "Drv/Ip/SocketComponentHelper.hpp"
#include "Drv/Ip/TcpClientSocket.hpp"
#include "Fw/Types/String.hpp"
#include "Os/Os.hpp"

class Link : public Drv::SocketComponentHelper {
  public:
    Drv::TcpClientSocket m_socket;
    std::atomic<U32> m_foreign{0};  //!< Bytes of the second connection that came although this link is closed

  private:
    Drv::IpSocket& getSocketHandler() override { return m_socket; }
    Fw::Buffer getBuffer() override { return Fw::Buffer(m_data, sizeof(m_data)); }
    void connected() override {}
    void sendBuffer(Fw::Buffer buffer, Drv::SocketIpStatus status) override {
        const bool foreign = (status == Drv::SOCK_SUCCESS) && (buffer.getSize() > 0) && (m_data[0] == 0x22);
        m_foreign += (foreign && !this->isOpened()) ? 1 : 0;
    }
    U8 m_data[1];
};
static Link& primary = *new Link;  // never destroyed, because tasks still run at the end
static Link& backup = *new Link;

static void transmit(void*) {
    const U8 byte = 0x55;
    for (U32 i = 0; (i < 1000) && (primary.send(&byte, 1) == Drv::SOCK_SUCCESS); i++) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
    }
    (void)backup.open();
    backup.start(Fw::String("backup"), 16);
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
        U8 bytes[1000];
        (void)::memset(bytes, 0x11, sizeof(bytes));
        const int first = ::accept(server, nullptr, nullptr);
        (void)::recv(first, bytes, 1, 0);  // the client sends
        bytes[0] = 0x11;
        (void)::send(first, bytes, sizeof(bytes), 0);
        (void)::usleep(1000);  // the read task is busy with them
        const linger reset{1, 0};
        (void)::setsockopt(first, SOL_SOCKET, SO_LINGER, &reset, sizeof(reset));
        (void)::close(first);
        const int second = ::accept(server, nullptr, nullptr);
        (void)::sleep(1);
        for (U8 byte = 0x22, i = 0; (i < 10) && (::send(second, &byte, 1, 0) == 1); i++) {
            (void)::usleep(10000);
        }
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
    for (Link* const link : {&primary, &backup}) {
        (void)link->m_socket.configure("127.0.0.1", port, 1, 0);
        link->setAutomaticOpen(false);
    }
    if (primary.open() != Drv::SOCK_SUCCESS) {
        return 2;
    }
    Os::Task* const sender = new Os::Task;
    (void)sender->start(Os::Task::Arguments(Fw::String("send"), transmit, nullptr, 20));
    primary.start(Fw::String("primary"), 16);
    (void)sender->join();
    (void)Os::Task::delay(Fw::TimeInterval(4, 0));
    if (primary.m_foreign > 0) {
        (void)::printf("FAILED: the primary link delivered %u bytes of the backup link\n", primary.m_foreign.load());
        return 1;
    }
    return 0;
}
