#include "common/logger.h"

std::shared_ptr<spdlog::logger> Logger::s_logger = nullptr;

void Logger::Init()
{
    if (!s_logger)
    {
        s_logger = spdlog::stdout_color_mt("interview-scheduler");
        s_logger->set_level(spdlog::level::trace);
        // Include short file name (%s) and function name (%!) in pattern
        s_logger->set_pattern("[%H:%M:%S.%e] [%^%l%$] [%t] [%s %!] %v");
    }
}

std::shared_ptr<spdlog::logger> Logger::Get()
{
    if (!s_logger)
    {
        Init();
    }
    return s_logger;
}