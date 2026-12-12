#include "target_bitrate_helper/random_target_bitrate.h"

// File-local: a 64-bit seed from two 32-bit std::random_device draws.
static std::uint64_t random_seed()
{
    std::random_device device;
    return (static_cast<std::uint64_t>(device()) << 32U) | device();
}

RandomTargetBitrate::RandomTargetBitrate() : RandomTargetBitrate(random_seed()) {}

RandomTargetBitrate::RandomTargetBitrate(std::uint64_t seed) : m_seed(seed), m_gen(seed) {}

std::vector<uint64_t> RandomTargetBitrate::GetTargetBitrateKbps() const
{
    std::uniform_int_distribution<uint64_t> dist(MIN_VALUE_KBPS, MAX_VALUE_KBPS);
    std::vector<uint64_t> result;
    result.reserve(NUM_TUNNELS);
    for (std::size_t i = 0; i < NUM_TUNNELS; ++i)
    {
        result.push_back(dist(m_gen));
    }
    return result;
}

std::uint64_t RandomTargetBitrate::Seed() const
{
    return m_seed;
}
