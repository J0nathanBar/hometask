#include "components/scheduler/proportional_bound.h"
#include "models/packet.h"
#include "scheduler/proportional_selector.h"
#include "target_bitrate_helper/const_target_bitrate.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <gtest/gtest.h>
#include <random>
#include <stdexcept>
#include <string>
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

TEST(ProportionalSelectorTest, LeadingZeroTargets_FirstNonZeroIsStartingCandidate)
{
    ProportionalSelector selector({0, 0, 1000, 3000});
    // Weights 1:3 on tunnels 2 and 3; scores (bytes + 1) / w in units of one packet:
    //   (1, 1/3) -> 3, (1, 2/3) -> 3, (1, 1) tie -> 2, (2, 1) -> 3, (2, 4/3) -> 3, (2, 5/3) -> 3,
    //   (2, 2) tie -> 2, (3, 2) -> 3. After 8 packets: 2 and 6.
    const Packet packet(0, 100);
    for (std::uint64_t expected : {3U, 3U, 2U, 3U, 3U, 3U, 2U, 3U})
    {
        EXPECT_EQ(selector.SelectTunnel(packet), expected);
    }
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

TEST(ProportionalSelectorTest, AdversarialSizes_BoundHoldsAfterEveryPacket)
{
    // Orders that the proof must survive but a smooth permutation never produces.
    std::mt19937 rng(7); // fixed seed: deterministic
    std::bernoulli_distribution coin(0.5);
    const std::vector<std::pair<std::string, std::function<std::size_t(std::uint64_t)>>> patterns{
        {"alternating min/max", [](std::uint64_t i) { return i % 2 == 0 ? MIN_SIZE : MAX_SIZE; }},
        {"bursts of 50", [](std::uint64_t i) { return (i / 50) % 2 == 0 ? MIN_SIZE : MAX_SIZE; }},
        {"one max per 14 min", [](std::uint64_t i) { return i % 15 == 14 ? MAX_SIZE : MIN_SIZE; }},
        {"seeded bimodal", [&](std::uint64_t) { return coin(rng) ? MIN_SIZE : MAX_SIZE; }},
        {"all max", [](std::uint64_t) { return MAX_SIZE; }},
    };
    const std::vector<std::uint64_t> targets{2000, 4000, 8000, 16000};
    for (const auto& [name, size_of] : patterns)
    {
        ProportionalSelector selector(targets);
        std::vector<std::uint64_t> bytes(targets.size(), 0);
        for (std::uint64_t i = 0; i < 50000; ++i)
        {
            const Packet packet(i, size_of(i));
            bytes[selector.SelectTunnel(packet)] += packet.m_size_bytes;
            ASSERT_EQ(CheckProportionalBound(bytes, targets, MAX_SIZE), "")
                << name << ", after packet " << i;
        }
    }
}

TEST(ProportionalSelectorTest, ConstTargetBitrateHelper_BoundHoldsAfterEveryPacket)
{
    const std::vector<std::uint64_t> targets = ConstTargetBitrate().GetTargetBitrateKbps();
    ASSERT_EQ(targets, (std::vector<std::uint64_t>{2000, 4000, 8000, 16000}));
    ProportionalSelector selector(targets);
    std::vector<std::uint64_t> bytes(targets.size(), 0);
    for (std::uint64_t i = 0; i < 20000; ++i)
    {
        const Packet packet(i, mixed_size(i));
        bytes[selector.SelectTunnel(packet)] += packet.m_size_bytes;
        ASSERT_EQ(CheckProportionalBound(bytes, targets, MAX_SIZE), "") << "after packet " << i;
    }
}

TEST(ProportionalSelectorTest, SetTargets_CarriesByteDeviationFromIdealShare)
{
    ProportionalSelector selector({1, 2});
    selector.SelectTunnel(Packet(0, 1000)); // t1
    selector.SelectTunnel(Packet(1, 1000)); // t0 (tie)
    ASSERT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{1000, 1000}));

    // S = 2000. Old ideal 666 / 1333, so t0 is +334 and t1 is -333.
    // New ideal 1500 / 500, plus the carried deviation.
    selector.SetTargets({3, 1});
    EXPECT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{1834, 167}));
}

TEST(ProportionalSelectorTest, SetTargets_DebtLargerThanNewShare_ClampedToZero)
{
    ProportionalSelector selector({1, 2});
    selector.SelectTunnel(Packet(0, 1000));
    selector.SelectTunnel(Packet(1, 1000)); // {1000, 1000}: t1 is 333 behind

    // New ideal for t1 is 2000 / 1001 = 1 byte, less than its 333 B debt.
    selector.SetTargets({1000, 1});
    EXPECT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{2332, 0}));
}

TEST(ProportionalSelectorTest, SetTargets_EnabledTunnelStartsAtCommonLevel_DisabledIsZeroed)
{
    ProportionalSelector selector({0, 2, 2});
    for (int i = 0; i < 4; ++i)
    {
        selector.SelectTunnel(Packet(0, 500));
    }
    ASSERT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{0, 1000, 1000}));

    selector.SetTargets({4, 2, 2}); // t0 enabled at its ideal share 4·2000/8; no deviations
    EXPECT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{1000, 500, 500}));

    selector.SetTargets({4, 0, 2}); // t1 disabled; S = 2000, new ideals 1333 / 0 / 666
    EXPECT_EQ(selector.BytesAssigned(), (std::vector<std::uint64_t>{1333, 0, 666}));
    for (int i = 0; i < 30; ++i)
    {
        EXPECT_NE(selector.SelectTunnel(Packet(0, 500)), 1U);
    }
}

TEST(ProportionalSelectorTest, SetTargets_Invalid_ThrowsAndChangesNothing)
{
    ProportionalSelector selector({2000, 4000, 8000, 16000});
    ProportionalSelector reference({2000, 4000, 8000, 16000});
    for (std::uint64_t i = 0; i < 50; ++i)
    {
        selector.SelectTunnel(Packet(i, mixed_size(i)));
        reference.SelectTunnel(Packet(i, mixed_size(i)));
    }
    const std::vector<std::uint64_t> bytes_before = selector.BytesAssigned();

    EXPECT_THROW(selector.SetTargets({}), std::invalid_argument);
    EXPECT_THROW(selector.SetTargets({0, 0, 0, 0}), std::invalid_argument);
    EXPECT_THROW(selector.SetTargets({1000, 1000, 1000}), std::invalid_argument);

    EXPECT_EQ(selector.BytesAssigned(), bytes_before);
    for (std::uint64_t i = 50; i < 200; ++i)
    {
        const Packet packet(i, mixed_size(i));
        ASSERT_EQ(selector.SelectTunnel(packet), reference.SelectTunnel(packet));
    }
}
