// nasa/fprime#5651, TlmPacketizer: one task sends the first value of each channel, another one asks for it at about the
// same time. The answer has to be "no value yet" or the value. No channel ever gets the value 0.
//
// Reported failure: returned VALID for channel \d+ with a value that was never written
#include <cstdio>
#include "Fw/Types/String.hpp"
#include "Os/Os.hpp"
#include "Svc/TlmPacketizer/TlmPacketizer.hpp"

static constexpr FwChanIdType CHANNELS = 20;
static constexpr U32 VALUE = 0xA5A5A5A5;
static Svc::TlmPacketizer* packetizer = nullptr;
static FwChanIdType wrong = 0;  // read after the reader has ended

static void sendValues(void*) {
    for (FwChanIdType id = 1; id <= CHANNELS; id++) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
        Fw::Time time;
        Fw::TlmBuffer value;
        (void)value.serializeFrom(VALUE);
        packetizer->get_TlmRecv_InputPort(0)->invoke(id, time, value);
    }
}

static void getValues(void*) {
    for (FwChanIdType id = 1; id <= CHANNELS; id++) {
        (void)Os::Task::delay(Fw::TimeInterval(0, 1000));
        Fw::Time time;
        Fw::TlmBuffer value;
        U32 number = 0;
        if (packetizer->get_TlmGet_InputPort(0)->invoke(id, time, value) == Fw::TlmValid::VALID) {
            (void)value.deserializeTo(number);
            if (number != VALUE) {
                wrong = id;
            }
        }
    }
}

int main() {
    Os::init();
    static Svc::TlmPacketizer component("packetizer");
    packetizer = &component;
    component.init(10, 0);
    static Svc::TlmPacketizerChannelEntry channels[CHANNELS];
    for (FwChanIdType i = 0; i < CHANNELS; i++) {
        channels[i] = {i + 1, sizeof(U32)};
    }
    static const Svc::TlmPacketizerPacket packet = {channels, 1, 0, CHANNELS};
    static const Svc::TlmPacketizerPacket ignored = {nullptr, 0, 0, 0};
    static const Svc::TlmPacketizerPacketList packets = {{&packet}, 1};
    component.setPacketList(packets, ignored, 0);

    Os::Task sender;
    Os::Task reader;
    (void)sender.start(Os::Task::Arguments(Fw::String("sender"), sendValues, nullptr, 30));
    (void)reader.start(Os::Task::Arguments(Fw::String("reader"), getValues, nullptr, 40));
    (void)sender.join();
    (void)reader.join();
    component.deinit();
    if (wrong != 0) {
        (void)std::printf("TlmGet returned VALID for channel %u with a value that was never written\n",
                          static_cast<unsigned>(wrong));
        return 1;
    }
    return 0;
}
