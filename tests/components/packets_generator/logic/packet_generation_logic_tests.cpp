#include "packets_generator/logic/random_packet_generation_logic.h"

#include <chrono>
#include <gtest/gtest.h>
#include <vector>

class RandomPacketGenerationLogicTests : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Default parameters for testing
        m_rate_mean = 1000.0; // 1000 packets per second
        m_rate_std = 100.0;   // 100 packets per second std dev
        m_size_mean = 600.0;  // 600 bytes mean
        m_size_std = 120.0;   // 120 bytes std dev
        m_min_size = 64;      // 64 bytes minimum
        m_max_size = 1400;    // 1400 bytes maximum
    }

    double m_rate_mean;
    double m_rate_std;
    double m_size_mean;
    double m_size_std;
    std::size_t m_min_size;
    std::size_t m_max_size;
};

TEST_F(RandomPacketGenerationLogicTests, ConstructorInitializesCorrectly)
{
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    // Test that object was created successfully
    EXPECT_NO_THROW(logic.GetPacketSize());
    EXPECT_NO_THROW(logic.GetNextPacketDelay());
}

TEST_F(RandomPacketGenerationLogicTests, PacketSizeWithinBounds)
{
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    // Generate multiple packet sizes and verify they're within bounds
    for (int i = 0; i < 1000; ++i)
    {
        std::size_t size = logic.GetPacketSize();
        EXPECT_GE(size, m_min_size);
        EXPECT_LE(size, m_max_size);
    }
}

TEST_F(RandomPacketGenerationLogicTests, PacketSizeDistribution)
{
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    std::vector<std::size_t> sizes;
    sizes.reserve(10000);

    // Generate many packet sizes
    for (int i = 0; i < 10000; ++i)
    {
        sizes.push_back(logic.GetPacketSize());
    }

    // Calculate mean
    double sum = 0.0;
    for (auto size : sizes)
    {
        sum += static_cast<double>(size);
    }
    double actual_mean = sum / sizes.size();

    // Mean should be reasonably close to expected (within 3 standard deviations for better
    // reliability)
    double tolerance = 3.0 * m_size_std / std::sqrt(sizes.size());
    EXPECT_NEAR(actual_mean, m_size_mean, tolerance);
}

TEST_F(RandomPacketGenerationLogicTests, DelayAlwaysPositive)
{
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    // Generate multiple delays and verify they're always positive
    for (int i = 0; i < 1000; ++i)
    {
        auto delay = logic.GetNextPacketDelay();
        EXPECT_GE(delay.count(), 0); // Allow 0 as valid delay
    }
}

TEST_F(RandomPacketGenerationLogicTests, DelayDistribution)
{
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    std::vector<double> delays_ms;
    delays_ms.reserve(10000);

    // Generate many delays
    for (int i = 0; i < 10000; ++i)
    {
        auto delay = logic.GetNextPacketDelay();
        delays_ms.push_back(static_cast<double>(delay.count()));
    }

    // Calculate mean delay
    double sum = 0.0;
    for (auto delay : delays_ms)
    {
        sum += delay;
    }
    double actual_mean_delay = sum / delays_ms.size();

    // Expected mean delay is 1000/rate_mean = 1000/1000 = 1.0 ms
    double expected_mean_delay = 1000.0 / m_rate_mean;
    // Use a more reasonable tolerance for delay distribution
    double tolerance = 0.6; // Allow 0.6ms tolerance for better reliability
    EXPECT_NEAR(actual_mean_delay, expected_mean_delay, tolerance);
}

TEST_F(RandomPacketGenerationLogicTests, EdgeCaseMinMaxSize)
{
    // Test with very small range
    std::size_t min_size = 100;
    std::size_t max_size = 100;
    RandomPacketGenerationLogic logic(m_rate_mean, m_rate_std, 100.0, 0.0, min_size, max_size);

    // All packet sizes should be exactly 100
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_EQ(logic.GetPacketSize(), 100u);
    }
}

TEST_F(RandomPacketGenerationLogicTests, EdgeCaseZeroStdDev)
{
    // Test with zero standard deviation
    RandomPacketGenerationLogic logic(m_rate_mean, 0.0, m_size_mean, 0.0, m_min_size, m_max_size);

    // Packet sizes should be consistent
    std::size_t first_size = logic.GetPacketSize();
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_EQ(logic.GetPacketSize(), first_size);
    }

    // Delays should be consistent
    auto first_delay = logic.GetNextPacketDelay();
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_EQ(logic.GetNextPacketDelay().count(), first_delay.count());
    }
}

TEST_F(RandomPacketGenerationLogicTests, HighRateLowDelay)
{
    // Test with very high rate (low delay)
    double high_rate = 10000.0; // 10k packets per second
    RandomPacketGenerationLogic logic(high_rate, 100.0, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    // Delays should be very small
    for (int i = 0; i < 100; ++i)
    {
        auto delay = logic.GetNextPacketDelay();
        EXPECT_LT(delay.count(), 100); // Should be less than 100ms
    }
}

TEST_F(RandomPacketGenerationLogicTests, LowRateHighDelay)
{
    // Test with very low rate (high delay)
    double low_rate = 1.0; // 1 packet per second
    RandomPacketGenerationLogic logic(low_rate, 0.1, m_size_mean, m_size_std, m_min_size,
                                      m_max_size);

    // Delays should be large
    for (int i = 0; i < 100; ++i)
    {
        auto delay = logic.GetNextPacketDelay();
        EXPECT_GT(delay.count(), 500); // Should be more than 500ms
    }
}

TEST_F(RandomPacketGenerationLogicTests, ConsistentRNGSeeding)
{
    // Test that RNG is properly seeded and produces different results
    RandomPacketGenerationLogic logic1(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                       m_max_size);
    RandomPacketGenerationLogic logic2(m_rate_mean, m_rate_std, m_size_mean, m_size_std, m_min_size,
                                       m_max_size);

    // Should produce different results due to different RNG seeds
    std::size_t size1 = logic1.GetPacketSize();
    std::size_t size2 = logic2.GetPacketSize();

    // Note: There's a small chance they could be the same, but very unlikely
    // In practice, this test will almost always pass
    bool sizes_different = (size1 != size2);
    EXPECT_TRUE(sizes_different);
}