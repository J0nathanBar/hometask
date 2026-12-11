#include "target_bitrate_helper/const_target_bitrate.h"

std::vector<uint64_t> ConstTargetBitrate::GetTargetBitrateKbps() const
{
    std::vector<uint64_t> result;
    result.reserve(NUM_TUNNELS);

    uint64_t current_value = START_VALUE_KBPS;
    for (std::size_t i = 0; i < NUM_TUNNELS; ++i)
    {
        result.push_back(current_value);
        current_value *= MULTIPLIER;
    }

    return result;
}