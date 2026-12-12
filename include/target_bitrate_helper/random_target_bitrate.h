#pragma once

#include "abstract/i_target_bitrate_helper.h"

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

// Returns NUM_TUNNELS random targets in [MIN_VALUE_KBPS, MAX_VALUE_KBPS], new values on every call.
//
// The generator is seeded once, at construction, and keeps drawing (it used to be re-created with
// seed 42 on every call, so every call returned the same vector: bug B1). The default constructor
// seeds from std::random_device; pass a seed for a reproducible sequence. Seed() returns the seed
// in use so a run can be logged and replayed.
//
// Threading: GetTargetBitrateKbps() advances internal state, so calls must not overlap. Calls
// from different threads are fine if they are ordered (e.g. the constructor's thread, then only
// the scheduler's dispatcher thread).
class RandomTargetBitrate : public ITargetBitrateHelper
{
  public:
    RandomTargetBitrate();
    explicit RandomTargetBitrate(std::uint64_t seed);
    virtual ~RandomTargetBitrate() = default;

    std::vector<uint64_t> GetTargetBitrateKbps() const override;

    std::uint64_t Seed() const;

  private:
    static constexpr std::size_t NUM_TUNNELS = 4;
    static constexpr uint64_t MIN_VALUE_KBPS = 1000;
    static constexpr uint64_t MAX_VALUE_KBPS = 10000;

    std::uint64_t m_seed;
    // mutable: drawing advances the generator, but the interface method is const.
    mutable std::mt19937_64 m_gen;
};
