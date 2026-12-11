#include "common/yaml_config.h"

#include <gtest/gtest.h>
#include <memory>
#include <yaml-cpp/yaml.h>

static std::shared_ptr<YamlConfig> MakeConfig()
{
    const char* kYaml = R"YAML(
packet_generator:
  - type: random
    var:
      rate_mean: 1200.0
      rate_std: 300.0
      size_mean: 600.0
      size_std: 120.0
      min_size: 64
      max_size: 1400
  - type: random
    var:
      rate_mean: 800.0
      rate_std: 150.0
      size_mean: 500.0
      size_std: 100.0
      min_size: 32
      max_size: 1000
)YAML";
    YAML::Node root = YAML::Load(kYaml);
    return std::make_shared<YamlConfig>(root);
}

static std::shared_ptr<YamlConfig> MakeConfigFromFile()
{
    // Try multiple possible paths to work from both source and build directories
    std::vector<std::string> possible_paths = {
        "tests/configs/default.yaml",      // From source directory
        "../tests/configs/default.yaml",   // From build directory
        "../../tests/configs/default.yaml" // From build/tests directory
    };

    for (const auto& path : possible_paths)
    {
        try
        {
            return YamlConfig::LoadFromFile(path);
        }
        catch (const std::exception&)
        {
            // Continue to next path
        }
    }

    // If all paths fail, throw an exception
    throw std::runtime_error("Could not load config file from any of the expected locations");
}

// In-memory YAML tests (matches tests/configs/default.yaml schema)
TEST(YamlConfigTests, SizeCountsGenerators)
{
    auto cfg = MakeConfig();
    EXPECT_EQ(cfg->Size("packet_generator"), 2u);
}

TEST(YamlConfigTests, GetStringType)
{
    auto cfg = MakeConfig();
    EXPECT_EQ(cfg->GetString("packet_generator", "0", "type"), "random");
}

TEST(YamlConfigTests, GetDoubleRateMean)
{
    auto cfg = MakeConfig();
    EXPECT_DOUBLE_EQ(cfg->GetDouble("packet_generator", "0", "var", "rate_mean"), 1200.0);
}

TEST(YamlConfigTests, GetSizeTMinSize)
{
    auto cfg = MakeConfig();
    EXPECT_EQ(cfg->GetSizeT("packet_generator", "0", "var", "min_size"),
              static_cast<std::size_t>(64));
}

TEST(YamlConfigTests, MissingInt64Throws)
{
    auto cfg = MakeConfig();
    EXPECT_ANY_THROW(cfg->GetInt64("packet_generator", "0", "id"));
}

TEST(YamlConfigTests, GetListOnObjectsThrows)
{
    auto cfg = MakeConfig();
    EXPECT_ANY_THROW(cfg->GetList("packet_generator"));
}

// File-based tests using tests/configs/default.yaml schema
TEST(YamlConfigTests_File, SizeCountsGenerators)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_EQ(cfg->Size("packet_generator"), 2u);
}

TEST(YamlConfigTests_File, GetStringType)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_EQ(cfg->GetString("packet_generator", "0", "type"), "random");
}

TEST(YamlConfigTests_File, GetDoubleRateMean)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_DOUBLE_EQ(cfg->GetDouble("packet_generator", "0", "var", "rate_mean"), 1200.0);
}

TEST(YamlConfigTests_File, GetSizeTMinSize)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_EQ(cfg->GetSizeT("packet_generator", "0", "var", "min_size"),
              static_cast<std::size_t>(64));
}

TEST(YamlConfigTests_File, GetInt64MissingThrows)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_ANY_THROW(cfg->GetInt64("packet_generator", "0", "id"));
}

TEST(YamlConfigTests_File, GetListOnObjectsThrows)
{
    auto cfg = MakeConfigFromFile();
    EXPECT_ANY_THROW(cfg->GetList("packet_generator"));
}