#include "target_bitrate_helper/random_target_bitrate.h"

#include <random>

std::vector<uint64_t> RandomTargetBitrate::GetTargetBitrateKbps() const
{
    std::vector<uint64_t> result;
    result.reserve(NUM_TUNNELS);

    // Use a deterministic random number generator for consistent results
    std::mt19937 gen(42); // Fixed seed for reproducible results
    std::uniform_int_distribution<uint64_t> dist(MIN_VALUE_KBPS, MAX_VALUE_KBPS);

    for (std::size_t i = 0; i < NUM_TUNNELS; ++i)
    {
        result.push_back(dist(gen));
    }

    return result;
}