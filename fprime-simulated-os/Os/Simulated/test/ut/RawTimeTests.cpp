// ======================================================================
// \title fprime-simulated-os/Os/Simulated/test/ut/RawTimeTests.cpp
// \brief runs the common Os::RawTime tests in virtual time
//
// Derived from Os/Posix/test/ut/PosixRawTimeTests.cpp of F Prime and changed for this library.
// ======================================================================
#include <gtest/gtest.h>
#include "Os/Posix/RawTime.hpp"
#include "Os/test/ut/rawtime/CommonTests.hpp"
#include "Os/test/ut/rawtime/RulesHeaders.hpp"
#include "STest/Random/Random.hpp"
#include "fprime-simulated-os/Os/Simulated/Host.hpp"
#include "fprime-simulated-os/Os/Simulated/Kernel.hpp"

using namespace Os::Simulated;

// The bounds come from the C++ library, which may read the clock of the host. In virtual time the clock was read not
// longer ago than the longest charge, because the calling task is the only one.
void Os::Test::RawTime::assert_and_update_now(const Os::RawTime& raw_time_under_test,
                                              const std::chrono::system_clock::time_point&,
                                              const std::chrono::system_clock::time_point&,
                                              std::chrono::system_clock::time_point& shadow_time) {
    const timespec& time = static_cast<const Os::Posix::RawTime::PosixRawTimeHandle*>(
                               const_cast<Os::RawTime&>(raw_time_under_test).getHandle())
                               ->m_timespec;
    const Kernel::Nanos read =
        (static_cast<U64>(time.tv_sec) - Host::EPOCH) * Kernel::SECOND + static_cast<U64>(time.tv_nsec);
    EXPECT_LE(read, Kernel::now());
    EXPECT_LE(Kernel::now() - read, Kernel::SECOND / 10 + 1000);  // and the resolution of the clock
    shadow_time = std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(
        std::chrono::seconds{time.tv_sec} + std::chrono::nanoseconds{time.tv_nsec}));
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    STest::Random::seed();
    Host::use();
    return RUN_ALL_TESTS();
}
