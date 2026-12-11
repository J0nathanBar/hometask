#include "common/yaml_config.h"
#include "mocks/mock_packet_generator.h"
#include "mocks/mock_scheduler.h"
#include "packets_generator/manager/packet_generator_manager.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <yaml-cpp/yaml.h>

class PacketGeneratorManagerTests : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Create test configuration
        const char* kYaml = R"YAML(
packet_generator:
  types:
    - id: 1
      type: random
      var:
        rate_mean: 1200.5
        rate_std: 300.25
        size_mean: 600.0
        size_std: 120.0
        min_size: 64
        max_size: 1400
    - id: 2
      type: random
      var:
        rate_mean: 800.0
        rate_std: 100.0
        size_mean: 500.0
        size_std: 80.0
        min_size: 128
        max_size: 1200
)YAML";

        YAML::Node root = YAML::Load(kYaml);
        m_config = std::make_shared<YamlConfig>(root);
      
        m_scheduler = std::make_shared<MockScheduler>();

        m_manager = std::make_unique<PacketGeneratorManager>(m_config, m_scheduler);
    }

    void TearDown() override
    {
        m_manager.reset();
        m_config.reset();
        m_scheduler.reset();
    }

    std::shared_ptr<YamlConfig> m_config;
    std::shared_ptr<MockScheduler> m_scheduler;
    std::unique_ptr<PacketGeneratorManager> m_manager;
};

// Test cases will be added here
TEST_F(PacketGeneratorManagerTests, InitializeTest)
{
    m_manager->Initialize();
    
    EXPECT_NO_THROW(m_manager->Start());
    
    EXPECT_NO_THROW(m_manager->Stop());
    
    EXPECT_NO_THROW(m_manager->Start());
    EXPECT_NO_THROW(m_manager->Stop());
}

TEST_F(PacketGeneratorManagerTests, StartTest)
{
    // TODO: Add test implementation
}

TEST_F(PacketGeneratorManagerTests, StopTest)
{
    // TODO: Add test implementation
}