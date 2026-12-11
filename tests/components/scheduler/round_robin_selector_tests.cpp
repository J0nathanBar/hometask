#include "models/packet.h"
#include "scheduler/round_robin_scheduler.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <stdexcept>

TEST(RoundRobinSelectorTest, FourTunnels_CyclesInOrder)
{
    RoundRobinSelector selector(4);
    const Packet packet(0, 100);
    for (std::uint64_t expected : {0U, 1U, 2U, 3U, 0U, 1U, 2U, 3U, 0U})
    {
        EXPECT_EQ(selector.SelectTunnel(packet), expected);
    }
    EXPECT_EQ(selector.TunnelCount(), 4U);
}

TEST(RoundRobinSelectorTest, IgnoresPacketSize)
{
    RoundRobinSelector selector(3);
    EXPECT_EQ(selector.SelectTunnel(Packet(0, 1200)), 0U);
    EXPECT_EQ(selector.SelectTunnel(Packet(1, 100)), 1U);
    EXPECT_EQ(selector.SelectTunnel(Packet(2, 1200)), 2U);
    EXPECT_EQ(selector.SelectTunnel(Packet(3, 100)), 0U);
}

TEST(RoundRobinSelectorTest, SingleTunnel_AlwaysZero)
{
    RoundRobinSelector selector(1);
    const Packet packet(0, 100);
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_EQ(selector.SelectTunnel(packet), 0U);
    }
}

TEST(RoundRobinSelectorTest, ZeroTunnels_Throws)
{
    EXPECT_THROW(RoundRobinSelector(0), std::invalid_argument);
}
