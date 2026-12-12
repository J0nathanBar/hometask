#include "components/scheduler/proportional_bound.h"
#include "models/packet.h"
#include "scheduler/proportional_selector.h"
#include "target_bitrate_helper/const_target_bitrate.h"

#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <stdexcept>
#include <vector>

namespace
{
    constexpr std::size_t MIN_SIZE = 32;
    constexpr std::size_t MAX_SIZE = 1400;

    // Deterministic sizes spread over [MIN_SIZE, MAX_SIZE].
    std::size_t mixed_size(std::uint64_t i)
    {
        return MIN_SIZE + (i * 7919U) % (MAX_SIZE - MIN_SIZE + 1);
    }
} // namespace

TEST(ProportionalSelectorTest, EmptyTargets_Throws)
{
    EXPECT_THROW(ProportionalSelector(std::vector<std::uint64_t>{}), std::invalid_argument);
}

TEST(ProportionalSelectorTest, AllZeroTargets_Throws)
{
    EXPECT_THROW(ProportionalSelector(std::vector<std::uint64_t>{0, 0, 0}), std::invalid_argument);
}

TEST(ProportionalSelectorTest, TunnelCountIsTargetCount)
{
    ProportionalSelector selector({2000, 4000, 8000, 16000});
    EXPECT_EQ(selector.TunnelCount(), 4U);
}

TEST(ProportionalSelectorTest, EqualTargets_TiesGoToLowestIndex)
{
    ProportionalSelector selector({5, 5, 5, 5});
    const Packet packet(0, 500);
    for (std::uint64_t expected : {0U, 1U, 2U, 3U, 0U, 1U, 2U, 3U})
    {
        EXPECT_EQ(selector.SelectTunnel(packet), expected);
    }
}

TEST(ProportionalSelectorTest, EqualSizes_EveryFifteenPacketsSplitOneTwoFourEight)
{
    ProportionalSelector selector({2000, 4000, 8000, 16000});
    std::vector<std::uint64_t> counts(4, 0);
    for (std::uint64_t i = 1; i <= 15 * 100; ++i)
    {
        ++counts[selector.SelectTunnel(Packet(i, 1000))];
        if (i % 15 == 0)
        {
            const std::uint64_t rounds = i / 15;
            ASSERT_EQ(counts,
                      (std::vector<std::uint64_t>{rounds, 2 * rounds, 4 * rounds, 8 * rounds}))
                << "after " << i << " packets";
        }
    }
}

TEST(ProportionalSelectorTest, ZeroTargetTunnel_NeverChosen)
{
    ProportionalSelector selector({3000, 0, 1000});
    std::vector<std::uint64_t> bytes(3, 0);
    for (std::uint64_t i = 0; i < 10000; ++i)
    {
        const Packet packet(i, mixed_size(i));
        const std::uint64_t tunnel = selector.SelectTunnel(packet);
        ASSERT_NE(tunnel, 1U);
        bytes[tunnel] += packet.m_size_bytes;
    }
    EXPECT_EQ(CheckProportionalBound(bytes, {3000, 0, 1000}, MAX_SIZE), "");
}

TEST(ProportionalSelectorTest, MixedSizes_BoundHoldsAfterEveryPacket)
{
    const std::vector<std::uint64_t> targets{2000, 4000, 8000, 16000};
    ProportionalSelector selector(targets);
    std::vector<std::uint64_t> bytes(4, 0);
    for (std::uint64_t i = 0; i < 100000; ++i)
    {
        const Packet packet(i, mixed_size(i));
        bytes[selector.SelectTunnel(packet)] += packet.m_size_bytes;
        ASSERT_EQ(CheckProportionalBound(bytes, targets, MAX_SIZE), "") << "after packet " << i;
    }

    // Long-run shares within 0.1% of 1/15, 2/15, 4/15, 8/15.
    std::uint64_t total = 0;
    for (std::uint64_t b : bytes)
    {
        total += b;
    }
    for (std::size_t i = 0; i < 4; ++i)
    {
        const double share = static_cast<double>(bytes[i]) / static_cast<double>(total);
        const double expected = static_cast<double>(targets[i]) / 30000.0;
        EXPECT_NEAR(share, expected, 0.001) << "tunnel " << i;
    }
}

TEST(ProportionalSelectorTest, ConstTargetBitrateHelper_BoundHolds)
{
    const std::vector<std::uint64_t> targets = ConstTargetBitrate().GetTargetBitrateKbps();
    ASSERT_EQ(targets, (std::vector<std::uint64_t>{2000, 4000, 8000, 16000}));
    ProportionalSelector selector(targets);
    std::vector<std::uint64_t> bytes(targets.size(), 0);
    for (std::uint64_t i = 0; i < 20000; ++i)
    {
        const Packet packet(i, mixed_size(i));
        bytes[selector.SelectTunnel(packet)] += packet.m_size_bytes;
    }
    EXPECT_EQ(CheckProportionalBound(bytes, targets, MAX_SIZE), "");
}
