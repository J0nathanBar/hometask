#include "common/yaml_config.h"

#include "common/logger.h"

#include <stdexcept>
#include <yaml-cpp/yaml.h>

static YAML::Node DeepClone(const YAML::Node& n)
{
    YAML::Emitter out;
    out << n;
    return YAML::Load(out.c_str());
}

YamlConfig::YamlConfig(YAML::Node root)
{
    m_root = DeepClone(root);
}

std::shared_ptr<YamlConfig> YamlConfig::LoadFromFile(const std::string& path)
{
    return std::make_shared<YamlConfig>(YAML::LoadFile(path));
}

std::size_t YamlConfig::SizeVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    return (node && node.IsSequence()) ? node.size() : 0;
}

std::int64_t YamlConfig::GetInt64Vec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    if (!node)
        throw std::runtime_error("Config path not found");
    return node.as<std::int64_t>();
}

std::size_t YamlConfig::GetSizeTVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    if (!node)
        throw std::runtime_error("Config path not found");
    return node.as<std::size_t>();
}

double YamlConfig::GetDoubleVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    if (!node)
        throw std::runtime_error("Config path not found");
    return node.as<double>();
}

std::string YamlConfig::GetStringVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    if (!node)
        throw std::runtime_error("Config path not found");
    return node.as<std::string>();
}

std::vector<std::string> YamlConfig::GetListVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    if (!node)
        throw std::runtime_error("Config path not found");
    if (!node.IsSequence())
        throw std::runtime_error("Config path is not a sequence");

    std::vector<std::string> result;
    result.reserve(node.size());
    for (const auto& item : node)
        result.push_back(item.as<std::string>());
    return result;
}

void YamlConfig::Print() const
{
    YAML::Emitter out;
    out << m_root;
    LOG_INFO("Config (root):\n{}", std::string(out.c_str()));
}

void YamlConfig::PrintVec(const std::vector<std::string>& path) const
{
    YAML::Node node = traverse_vec(path);
    YAML::Emitter out;
    out << node;
    LOG_INFO("Config at path:\n{}", std::string(out.c_str()));
}

YAML::Node YamlConfig::traverse_vec(const std::vector<std::string>& path) const
{
    YAML::Node node = DeepClone(m_root);

    for (const auto& key : path)
    {
        if (!node || !node.IsDefined())
            return YAML::Node();

        if (node.IsMap())
        {
            YAML::Node next;
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                if (it->first.as<std::string>() == key)
                {
                    next = it->second;
                    break;
                }
            }
            if (!next)
                return YAML::Node();
            node = next;
        }
        else if (node.IsSequence())
        {
            std::size_t idx{};
            try
            {
                idx = static_cast<std::size_t>(std::stoul(key));
            }
            catch (...)
            {
                return YAML::Node();
            }
            if (idx >= node.size())
                return YAML::Node();
            node = node[idx];
        }
        else
        {
            return YAML::Node();
        }
    }

    return node;
}
