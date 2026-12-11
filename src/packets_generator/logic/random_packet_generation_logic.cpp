#include "packets_generator/logic/random_packet_generation_logic.h"

#include <algorithm>
#include <chrono>

RandomPacketGenerationLogic::RandomPacketGenerationLogic(double rate_mean, double rate_std,
                                                         double size_mean, double size_std,
                                                         std::size_t min_size, std::size_t max_size)
    : m_rate_mean(rate_mean), m_rate_std(rate_std), m_size_mean(size_mean), m_size_std(size_std),
      m_min_size(min_size), m_max_size(max_size), m_rng(std::random_device{}()),
      m_rate_dist(rate_mean, rate_std), m_size_dist(size_mean, size_std)
{
    // intentionally left blank
}

std::size_t RandomPacketGenerationLogic::GetPacketSize()
{
    double size_raw = m_size_dist(m_rng);
    return std::clamp(static_cast<std::size_t>(size_raw), m_min_size, m_max_size);
}

std::chrono::milliseconds RandomPacketGenerationLogic::GetNextPacketDelay()
{
    double rate = m_rate_dist(m_rng);
    rate = std::max(0.1, rate);      // Ensure positive rate
    double delay_ms = 1000.0 / rate; // Convert to milliseconds

    return std::chrono::milliseconds(static_cast<long>(delay_ms));
}