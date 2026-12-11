#include "mocks/mock_packet_generation_logic.h"
#include "mocks/mock_scheduler.h"
#include "packets_generator/generator/packet_generator.h"

#include <chrono>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <thread>

class PacketGeneratorTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        m_scheduler = std::make_shared<MockScheduler>();
        m_logic = std::make_shared<MockPacketGenerationLogic>();
        m_generator = std::make_unique<PacketGenerator>(1, m_scheduler, m_logic);

        // Set up default mock behavior
        ON_CALL(*m_logic, GetPacketSize()).WillByDefault(testing::Return(1000));
        ON_CALL(*m_logic, GetNextPacketDelay())
            .WillByDefault(testing::Return(std::chrono::milliseconds(100)));
    }

    void TearDown() override
    {
        if (m_generator && m_generator->IsRunning())
        {
            m_generator->Stop();
        }
    }

    std::shared_ptr<MockScheduler> m_scheduler;
    std::shared_ptr<MockPacketGenerationLogic> m_logic;
    std::unique_ptr<PacketGenerator> m_generator;
};

TEST_F(PacketGeneratorTest, Constructor_ValidParameters_ObjectCreated)
{
    EXPECT_NE(m_generator, nullptr);
    EXPECT_FALSE(m_generator->IsRunning());
}

TEST_F(PacketGeneratorTest, Start_WhenNotRunning_StartsGenerator)
{
    EXPECT_FALSE(m_generator->IsRunning());

    m_generator->Start();

    // Give some time for the thread to start
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    EXPECT_TRUE(m_generator->IsRunning());

    m_generator->Stop();
}

TEST_F(PacketGeneratorTest, Stop_WhenRunning_StopsGenerator)
{
    m_generator->Start();

    // Give some time for the thread to start
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    EXPECT_TRUE(m_generator->IsRunning());

    m_generator->Stop();

    // Give some time for the thread to stop
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    EXPECT_FALSE(m_generator->IsRunning());
}

TEST_F(PacketGeneratorTest, Start_WhenAlreadyRunning_DoesNothing)
{
    m_generator->Start();

    // Give some time for the thread to start
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    EXPECT_TRUE(m_generator->IsRunning());

    // Start again should not cause issues
    m_generator->Start();

    // Should still be running
    EXPECT_TRUE(m_generator->IsRunning());

    m_generator->Stop();
}

TEST_F(PacketGeneratorTest, Stop_WhenNotRunning_DoesNothing)
{
    EXPECT_FALSE(m_generator->IsRunning());

    // Stop when not running should not cause issues
    m_generator->Stop();

    // Should still not be running
    EXPECT_FALSE(m_generator->IsRunning());
}

TEST_F(PacketGeneratorTest, ThreadLifecycle_StartStopMultipleTimes)
{
    // Test multiple start/stop cycles
    for (int i = 0; i < 3; ++i)
    {
        m_generator->Start();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        EXPECT_TRUE(m_generator->IsRunning());

        m_generator->Stop();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        EXPECT_FALSE(m_generator->IsRunning());
    }
}

TEST_F(PacketGeneratorTest, GeneratorUsesProvidedLogic)
{
    // Test that the generator actually uses the provided logic
    // by checking that the logic methods are called during operation

    // Set up expectations for mock calls
    EXPECT_CALL(*m_logic, GetPacketSize()).Times(testing::AtLeast(1));
    EXPECT_CALL(*m_logic, GetNextPacketDelay()).Times(testing::AtLeast(1));

    // Start generator
    m_generator->Start();

    // Give some time for the generator to run and potentially use the logic
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Stop generator
    m_generator->Stop();

    // Verify the generator was running and then stopped
    EXPECT_FALSE(m_generator->IsRunning());
}