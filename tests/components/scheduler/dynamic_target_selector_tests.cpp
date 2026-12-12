#include "components/scheduler/proportional_bound.h"
#include "mocks/mock_target_bitrate_helper.h"
#include "models/packet.h"
#include "scheduler/dynamic_target_selector.h"
#include "scheduler/proportional_selector.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <numeric>
#include <random>
#include <stdexcept>
#include <vector>

using ::testing::Invoke;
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

TEST(DynamicTargetSelectorTest, PeriodOutOfRange_ThrowsWithoutQuerying)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps()).Times(0);
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::steady_clock::duration::zero()),
                 std::invalid_argument);
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::milliseconds(-1)),
                 std::invalid_argument);
    // Too long: steady_clock::now() + period could overflow in the dispatcher.
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::steady_clock::duration::max()),
                 std::invalid_argument);
    EXPECT_THROW(DynamicTargetSelector(helper, std::chrono::hours(1) + std::chrono::seconds(1)),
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

TEST(DynamicTargetSelectorTest, ChangedTargets_AppliedThroughSetTargets)
{
    auto helper = std::make_shared<MockTargetBitrateHelper>();
    EXPECT_CALL(*helper, GetTargetBitrateKbps())
        .WillOnce(Return(TARGETS))
        .WillRepeatedly(Return(NEW_TARGETS));
    DynamicTargetSelector selector(helper);
    ProportionalSelector reference(TARGETS);
    expect_same_choices(selector, reference, 0, 300);

    selector.Refresh();
    EXPECT_EQ(selector.Targets(), NEW_TARGETS);

    // Same choices as the reference after the same rescale: SetTargets is what Refresh applied.
    reference.SetTargets(NEW_TARGETS);
    expect_same_choices(selector, reference, 300, 1300);
}

// Long-run share when the targets change on every refresh. The ideal for each 25 ms window is
// the window's bytes split by that window's targets; the cumulative bytes per tunnel must stay
// within 0.2% of the cumulative ideal (measured worst: about 0.05%). Resetting the counters on
// each change (the first D14) fails this: the look-ahead gives the first packets of every window
// to the largest tunnel, so tunnel 0 fell 22-100% short with slow drift. Rescaling the counters
// (bytes·w'/w) failed it too: about 1% with random redraws at 5 packets per window.
TEST(DynamicTargetSelectorTest, TargetsChangingEveryRefresh_LongRunShareFollowsTargets)
{
    struct Scenario
    {
        const char* m_name;
        std::uint64_t m_packets_per_window;
        bool m_random_redraw; // else: slow drift around TARGETS that keeps their order
    };
    const std::vector<Scenario> scenarios{
        {"drift, 37 pkt/window (~1500 pkt/s)", 37, false},
        {"drift, 5 pkt/window (~200 pkt/s)", 5, false},
        {"random redraw, 37 pkt/window", 37, true},
        {"random redraw, 5 pkt/window", 5, true},
    };
    constexpr std::uint64_t WINDOWS = 4000; // 100 s of 25 ms windows

    for (const Scenario& scenario : scenarios)
    {
        SCOPED_TRACE(scenario.m_name);
        std::mt19937 rng(7);
        std::uniform_int_distribution<std::uint64_t> redraw(1000, 10000);
        std::uint64_t tick = 0;
        auto next_targets = [&]
        {
            std::vector<std::uint64_t> targets(TARGETS.size());
            for (std::size_t i = 0; i < targets.size(); ++i)
            {
                // Drift: +-20 kbps, different phase per tunnel, so every tick is a change.
                targets[i] = scenario.m_random_redraw ? redraw(rng)
                                                      : TARGETS[i] + 20 * ((tick + i) % 3) - 20;
            }
            ++tick;
            return targets;
        };
        auto helper = std::make_shared<MockTargetBitrateHelper>();
        EXPECT_CALL(*helper, GetTargetBitrateKbps()).WillRepeatedly(Invoke(next_targets));
        DynamicTargetSelector selector(helper);

        std::vector<std::uint64_t> actual(TARGETS.size(), 0);
        std::vector<double> ideal(TARGETS.size(), 0.0);
        std::uint64_t packet_id = 0;
        for (std::uint64_t window = 0; window < WINDOWS; ++window)
        {
            const std::vector<std::uint64_t> targets = selector.Targets();
            const double total_target =
                static_cast<double>(std::accumulate(targets.begin(), targets.end(), 0ULL));
            for (std::uint64_t p = 0; p < scenario.m_packets_per_window; ++p, ++packet_id)
            {
                const std::size_t size = 100 + (packet_id * 7919U) % 1101;
                actual[selector.SelectTunnel(Packet(packet_id, size))] += size;
                for (std::size_t i = 0; i < targets.size(); ++i)
                {
                    ideal[i] += static_cast<double>(size * targets[i]) / total_target;
                }
            }
            selector.Refresh();
        }
        for (std::size_t i = 0; i < TARGETS.size(); ++i)
        {
            const double error = (static_cast<double>(actual[i]) - ideal[i]) / ideal[i];
            EXPECT_LT(std::abs(error), 0.002) << "tunnel " << i << " error " << error * 100 << "%";
        }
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
