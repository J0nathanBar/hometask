#include "components/scheduler/proportional_bound.h"
#include "mocks/mock_target_bitrate_helper.h"
#include "models/packet.h"
#include "scheduler/dynamic_target_selector.h"
#include "scheduler/proportional_selector.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <stdexcept>
#include <vector>

using ::testing::Return;
using ::testing::Throw;

namespace
{
    const std::vector<std::uint64_t> TARGETS{2000, 4000, 8000, 16000};
    const std::vector<std::uint64_t> NEW_TARGETS{10000, 1000, 5000, 1000};
    constexpr std::size_t MIN_SIZE = 32;
    constexpr std::size_t MAX_SIZE = 1400;

    // Deterministic sizes spread over [MIN_SIZE, MAX_SIZE].
    std::size_t mixed_size(std::uint64_t i)
    {
        return MIN_SIZE + (i * 7919U) % (MAX_SIZE - MIN_SIZE + 1);
    }

    // Asserts that `selector` and `reference` pick the same tunnel for packets [first, last).
    void expect_same_choices(DynamicTargetSelector& selector, ProportionalSelector& reference,
                             std::uint64_t first, std::uint64_t last)
    {
        for (std::uint64_t i = first; i < last; ++i)
        {
            const Packet packet(i, mixed_size(i));
            ASSERT_EQ(selector.SelectTunnel(packet), reference.SelectTunnel(packet))
                << "packet " << i;
        }
    }
} // namespace

TEST(DynamicTargetSelectorTest, NullHelper_Throws)
{
    EXPECT_THROW(DynamicTargetSelector(nullptr), std::invalid_argument);
}

TEST(DynamicTargetSelectorTest, NonPositivePeriod_ThrowsWithoutQuerying)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps()).Times(0);
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::steady_clock::duration::zero()),
                 std::invalid_argument);
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::milliseconds(-1)),
                 std::invalid_argument);
}

TEST(DynamicTargetSelectorTest, InitialTargetsInvalid_Throws)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps())
        .WillOnce(Return(std::vector<std::uint64_t>{}))
        .WillOnce(Return(std::vector<std::uint64_t>{0, 0, 0, 0}));
    EXPECT_THROW(DynamicTargetSelector{helper}, std::invalid_argument);
    EXPECT_THROW(DynamicTargetSelector{helper}, std::invalid_argument);
}

TEST(DynamicTargetSelectorTest, QueriesOnceOnConstruction_DefaultPeriodIs25ms)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps()).Times(1).WillOnce(Return(TARGETS));
    DynamicTargetSelector selector(helper);

    EXPECT_EQ(selector.TunnelCount(), 4U);
    EXPECT_EQ(selector.Targets(), TARGETS);
    EXPECT_EQ(selector.RefreshPeriod(), std::chrono::milliseconds(25));
}

TEST(DynamicTargetSelectorTest, UnchangedTargets_CountersKept_SameChoicesAsStep2)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps()).WillRepeatedly(Return(TARGETS));
    DynamicTargetSelector selector(helper);
    ProportionalSelector reference(TARGETS); // never refreshed

    for (std::uint64_t block = 0; block < 100; ++block)
    {
        selector.Refresh();
        expect_same_choices(selector, reference, block * 7, block * 7 + 7);
    }
}

TEST(DynamicTargetSelectorTest, ChangedTargets_CountersRestart_NewSplitWithinBound)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps())
        .WillOnce(Return(TARGETS))
        .WillRepeatedly(Return(NEW_TARGETS));
    DynamicTargetSelector selector(helper);
    ProportionalSelector old_reference(TARGETS);
    expect_same_choices(selector, old_reference, 0, 300);

    selector.Refresh();
    EXPECT_EQ(selector.Targets(), NEW_TARGETS);

    // Same choices as a selector that starts from zero with the new targets: the counters
    // restarted (with kept counters, tunnel 0's 300 packets of history would change the picks).
    ProportionalSelector new_reference(NEW_TARGETS);
    std::vector<std::uint64_t> bytes(4, 0);
    for (std::uint64_t i = 300; i < 1300; ++i)
    {
        const Packet packet(i, mixed_size(i));
        const std::uint64_t tunnel = selector.SelectTunnel(packet);
        ASSERT_EQ(tunnel, new_reference.SelectTunnel(packet)) << "packet " << i;
        bytes[tunnel] += packet.m_size_bytes;
        ASSERT_EQ(CheckProportionalBound(bytes, NEW_TARGETS, MAX_SIZE), "") << "packet " << i;
    }
}

TEST(DynamicTargetSelectorTest, BadRefresh_ThrowsAndKeepsTargetsAndCounters)
{
    struct BadCase
    {
        const char* m_name;
        std::vector<std::uint64_t> m_targets;
        bool m_helper_throws;
    };
    const std::vector<BadCase> cases{
        {"empty", {}, false},
        {"all zero", {0, 0, 0, 0}, false},
        {"wrong size", {1000, 1000, 1000}, false},
        {"helper throws", {}, true},
    };

    for (const BadCase& bad : cases)
    {
        SCOPED_TRACE(bad.m_name);
        auto helper = std::make_shared<MockTargetBitrateHelper>();
        auto& expectation = EXPECT_CALL(*helper, GetTargetBitrateKbps()).WillOnce(Return(TARGETS));
        if (bad.m_helper_throws)
        {
            expectation.WillOnce(Throw(std::runtime_error("helper down")));
        }
        else
        {
            expectation.WillOnce(Return(bad.m_targets));
        }
        DynamicTargetSelector selector(helper);
        ProportionalSelector reference(TARGETS);
        expect_same_choices(selector, reference, 0, 100);

        EXPECT_ANY_THROW(selector.Refresh());

        EXPECT_EQ(selector.Targets(), TARGETS);
        expect_same_choices(selector, reference, 100, 300); // counters continue untouched
    }
}
