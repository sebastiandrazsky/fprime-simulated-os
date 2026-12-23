// nasa/fprime#5651, SocketComponentHelper::open: one task opens the connection, another one closes it at about the same
// time. Afterwards the component must be closed, or open with a descriptor that works. The ground station loses no
// connection.
//
// Reported failure: open without a descriptor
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
static U32 offset = 0;  // microseconds

static void open(void*) {
    (void)client->open();
}

static void close(void*) {
    (void)Os::Task::delay(Fw::TimeInterval(0, offset));
    client->close();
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
    if ((::bind(server, reinterpret_cast<sockaddr*>(&any), size) == 0) && (::listen(server, 64) == 0)) {
        (void)::getsockname(server, reinterpret_cast<sockaddr*>(&address), &size);
        (void)::signal(SIGABRT, [](int) { ::_exit(134); });  // no crash report of the host for each failure
    }
    static Drv::TcpClientComponentImpl component("client");
    client = &component;
    component.init(0);
    (void)component.configure("127.0.0.1", ntohs(address.sin_port));
    component.setAutomaticOpen(false);
    for (offset = 0; offset < 400; offset += 20) {
        Os::Task opener;
        Os::Task closer;
        (void)opener.start(Os::Task::Arguments(Fw::String("open"), open, nullptr, 10));
        (void)closer.start(Os::Task::Arguments(Fw::String("close"), close, nullptr, 20));
        (void)opener.join();
        (void)closer.join();
        const U8 data = 0;
        if (component.isOpened() && (component.send(&data, 1) != Drv::SOCK_SUCCESS)) {
            (void)::fprintf(stderr, "open without a descriptor after a close %u us later\n",
                            static_cast<unsigned>(offset));
            ::abort();
        }
        component.close();
    }
    return 0;
}
