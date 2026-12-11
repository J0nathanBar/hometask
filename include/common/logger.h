#pragma once

#include <memory>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

class Logger
{
  public:
    static void Init();
    static std::shared_ptr<spdlog::logger> Get();

    static void SetLevel(spdlog::level::level_enum level)
    {
        Get()->set_level(level);
    }

    static void SetLevelFromString(const std::string& level)
    {
        std::string lower;
        lower.resize(level.size());
        std::transform(level.begin(), level.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "trace")
            SetLevel(spdlog::level::trace);
        else if (lower == "debug")
            SetLevel(spdlog::level::debug);
        else if (lower == "info")
            SetLevel(spdlog::level::info);
        else if (lower == "warn" || lower == "warning")
            SetLevel(spdlog::level::warn);
        else if (lower == "error")
            SetLevel(spdlog::level::err);
        else if (lower == "critical" || lower == "fatal")
            SetLevel(spdlog::level::critical);
        else if (lower == "off")
            SetLevel(spdlog::level::off);
        else
            SetLevel(spdlog::level::info);
    }

  private:
    static std::shared_ptr<spdlog::logger> s_logger;
};

// Source-location aware logging macros using the default logger
#define LOG_TRACE(...) SPDLOG_LOGGER_TRACE(Logger::Get(), __VA_ARGS__)
#define LOG_DEBUG(...) SPDLOG_LOGGER_DEBUG(Logger::Get(), __VA_ARGS__)
#define LOG_INFO(...) SPDLOG_LOGGER_INFO(Logger::Get(), __VA_ARGS__)
#define LOG_WARN(...) SPDLOG_LOGGER_WARN(Logger::Get(), __VA_ARGS__)
#define LOG_ERROR(...) SPDLOG_LOGGER_ERROR(Logger::Get(), __VA_ARGS__)