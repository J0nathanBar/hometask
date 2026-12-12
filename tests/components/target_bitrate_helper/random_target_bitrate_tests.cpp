#include "target_bitrate_helper/random_target_bitrate.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <set>
#include <vector>

TEST(RandomTargetBitrateTest, ConsecutiveCalls_ReturnNewTargets)
{
    // Bug B1: a per-call mt19937(42) returned the same vector every time.
    RandomTargetBitrate helper(42);
    std::set<std::vector<std::uint64_t>> distinct;
    for (int i = 0; i < 100; ++i)
    {
        distinct.insert(helper.GetTargetBitrateKbps());
    }
    EXPECT_EQ(distinct.size(), 100U);
}

TEST(RandomTargetBitrateTest, SameSeed_SameSequence)
{
    RandomTargetBitrate first(123);
    RandomTargetBitrate second(123);
    EXPECT_EQ(first.Seed(), 123U);
    for (int i = 0; i < 50; ++i)
    {
        ASSERT_EQ(first.GetTargetBitrateKbps(), second.GetTargetBitrateKbps()) << "call " << i;
    }
}

TEST(RandomTargetBitrateTest, DefaultConstructed_FourTargetsInRange)
{
    RandomTargetBitrate helper;
    for (int i = 0; i < 1000; ++i)
    {
        const std::vector<std::uint64_t> targets = helper.GetTargetBitrateKbps();
        ASSERT_EQ(targets.size(), 4U);
        for (std::uint64_t target : targets)
        {
            ASSERT_GE(target, 1000U);
            ASSERT_LE(target, 10000U);
        }
    }
}
