#pragma once

#include "abstract/i_target_bitrate_helper.h"

#include <cstdint>
#include <vector>

class ConstTargetBitrate : public ITargetBitrateHelper
{
  public:
    ConstTargetBitrate() = default;
    virtual ~ConstTargetBitrate() = default;

    std::vector<uint64_t> GetTargetBitrateKbps() const override;

  private:
    static constexpr uint64_t START_VALUE_KBPS = 2000;
    static constexpr uint64_t MULTIPLIER = 2;
    static constexpr std::size_t NUM_TUNNELS = 4;
};