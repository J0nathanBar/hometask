#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

class IConfig
{
  public:
    virtual ~IConfig() = default;

    // Vector-based API
    virtual std::size_t SizeVec(const std::vector<std::string>& path) const = 0;
    virtual std::int64_t GetInt64Vec(const std::vector<std::string>& path) const = 0;
    virtual std::size_t GetSizeTVec(const std::vector<std::string>& path) const = 0;
    virtual double GetDoubleVec(const std::vector<std::string>& path) const = 0;
    virtual std::string GetStringVec(const std::vector<std::string>& path) const = 0;
    virtual std::vector<std::string> GetListVec(const std::vector<std::string>& path) const = 0;

    // Debug printing
    virtual void Print() const = 0;
    virtual void PrintVec(const std::vector<std::string>& path) const = 0;

    // Variadic convenience: config->Size("a","b","c")
    template <typename... Keys> std::size_t Size(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return SizeVec(path);
    }

    template <typename... Keys> std::int64_t GetInt64(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return GetInt64Vec(path);
    }

    template <typename... Keys> std::size_t GetSizeT(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return GetSizeTVec(path);
    }

    template <typename... Keys> double GetDouble(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return GetDoubleVec(path);
    }

    template <typename... Keys> std::string GetString(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return GetStringVec(path);
    }

    template <typename... Keys> std::vector<std::string> GetList(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return GetListVec(path);
    }

    template <typename... Keys> void Print(Keys... keys) const
    {
        std::vector<std::string> path{std::string(std::string_view(keys))...};
        return PrintVec(path);
    }
};