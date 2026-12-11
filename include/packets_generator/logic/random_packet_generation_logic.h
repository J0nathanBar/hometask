#pragma once

#include "packets_generator/logic/abstract/i_packet_generation_logic.h"

#include <random>

class RandomPacketGenerationLogic : public IPacketGenerationLogic
{
  public:
    RandomPacketGenerationLogic(double rate_mean, double rate_std, double size_mean,
                                double size_std, std::size_t min_size, std::size_t max_size);

    std::size_t GetPacketSize() override;
    std::chrono::milliseconds GetNextPacketDelay() override;

  private:
    double m_rate_mean;
    double m_rate_std;
    double m_size_mean;
    double m_size_std;
    std::size_t m_min_size;
    std::size_t m_max_size;

    std::mt19937 m_rng;
    std::normal_distribution<double> m_rate_dist;
    std::normal_distribution<double> m_size_dist;
};