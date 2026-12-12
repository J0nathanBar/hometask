#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Checks ProportionalSelector's guarantee against the ideal share target_i / sum(targets) of all
// bytes, with W = sum(targets) and L = max_packet_size:
//   overshoot of tunnel i  <= (N - 1) * L * target_i / W
//   undershoot of tunnel i <= (N - 1) * L * (W - target_i) / W  (follows from the overshoots)
// Multiplied through by W to stay in integers.
// Returns an empty string if the bound holds, otherwise a description of the first violation.
inline std::string CheckProportionalBound(const std::vector<std::uint64_t>& bytes_per_tunnel,
                                          const std::vector<std::uint64_t>& targets,
                                          std::uint64_t max_packet_size)
{
    std::uint64_t total_bytes = 0;
    std::uint64_t total_target = 0;
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        total_bytes += bytes_per_tunnel[i];
        total_target += targets[i];
    }
    const std::uint64_t slack = targets.size() - 1;
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        const std::uint64_t scaled_bytes = bytes_per_tunnel[i] * total_target;
        const std::uint64_t scaled_limit =
            targets[i] * total_bytes + slack * max_packet_size * targets[i];
        const std::uint64_t scaled_floor_slack =
            slack * max_packet_size * (total_target - targets[i]);
        if (scaled_bytes > scaled_limit ||
            scaled_bytes + scaled_floor_slack < targets[i] * total_bytes)
        {
            return "tunnel " + std::to_string(i) + " has " + std::to_string(bytes_per_tunnel[i]) +
                   " of " + std::to_string(total_bytes) + " bytes";
        }
    }
    return {};
}
