#pragma once

#include "common/abstract/i_config.h"
#include "common/logger.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <yaml-cpp/yaml.h>

class YamlConfig : public IConfig
{
  public:
    explicit YamlConfig(YAML::Node root);

    static std::shared_ptr<YamlConfig> LoadFromFile(const std::string& path);

    // Implement vector-based API from IConfig
    std::size_t SizeVec(const std::vector<std::string>& path) const override;
    std::int64_t GetInt64Vec(const std::vector<std::string>& path) const override;
    std::size_t GetSizeTVec(const std::vector<std::string>& path) const override;
    double GetDoubleVec(const std::vector<std::string>& path) const override;
    std::string GetStringVec(const std::vector<std::string>& path) const override;
    std::vector<std::string> GetListVec(const std::vector<std::string>& path) const override;

    // Debug printing
    void Print() const override;
    void PrintVec(const std::vector<std::string>& path) const override;

  private:
    YAML::Node traverse_vec(const std::vector<std::string>& path) const;

    YAML::Node m_root;
};
