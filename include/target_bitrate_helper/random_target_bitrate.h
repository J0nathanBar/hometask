#pragma once

#include "abstract/i_target_bitrate_helper.h"

#include <cstdint>
#include <vector>

class RandomTargetBitrate : public ITargetBitrateHelper
{
  public:
    RandomTargetBitrate() = default;
    virtual ~RandomTargetBitrate() = default;

    std::vector<uint64_t> GetTargetBitrateKbps() const override;

  private:
    static constexpr std::size_t NUM_TUNNELS = 4;
    static constexpr uint64_t MIN_VALUE_KBPS = 1000;
    static constexpr uint64_t MAX_VALUE_KBPS = 10000;
};