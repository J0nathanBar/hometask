#include "scheduler/proportional_selector.h"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

// File-local: sum of the values.
static std::uint64_t sum(const std::vector<std::uint64_t>& values)
{
    return std::accumulate(values.begin(), values.end(), std::uint64_t{0});
}

// File-local: returns the lowest index with a non-zero target; throws if there is none.
static std::size_t first_eligible_index(const std::vector<std::uint64_t>& targets_kbps)
{
    if (targets_kbps.empty())
    {
        throw std::invalid_argument("ProportionalSelector: targets are empty");
    }
    const auto first_non_zero = std::find_if(targets_kbps.begin(), targets_kbps.end(),
                                             [](std::uint64_t target) { return target != 0; });
    if (first_non_zero == targets_kbps.end())
    {
        throw std::invalid_argument("ProportionalSelector: all targets are zero");
    }
    return static_cast<std::size_t>(std::distance(targets_kbps.begin(), first_non_zero));
}

ProportionalSelector::ProportionalSelector(std::vector<std::uint64_t> targets_kbps)
    : m_targets_kbps(std::move(targets_kbps)), m_bytes_assigned(m_targets_kbps.size(), 0),
      m_first_eligible(first_eligible_index(m_targets_kbps))
{
}

void ProportionalSelector::SetTargets(const std::vector<std::uint64_t>& targets_kbps)
{
    if (targets_kbps.size() != m_targets_kbps.size())
    {
        throw std::invalid_argument("ProportionalSelector: SetTargets changes the tunnel count");
    }
    const std::size_t first_eligible = first_eligible_index(targets_kbps);
    std::vector<std::uint64_t> bytes = carried_bytes(targets_kbps);
    std::vector<std::uint64_t> targets_copy = targets_kbps; // may throw: do it before committing

    // Commit: swaps only, nothing below throws.
    m_targets_kbps.swap(targets_copy);
    m_bytes_assigned.swap(bytes);
    m_first_eligible = first_eligible;
}

// Keeps each tunnel's deviation from its ideal share, in bytes:
//   bytes_i' = ideal_i(new targets) + (bytes_i - ideal_i(old targets)),  ideal_i = w_i·S/W.
// The deviations sum to about 0, so S is kept up to rounding.
std::vector<std::uint64_t>
ProportionalSelector::carried_bytes(const std::vector<std::uint64_t>& targets_kbps) const
{
    const std::uint64_t total_bytes = sum(m_bytes_assigned);
    const std::uint64_t old_total_target = sum(m_targets_kbps);
    const std::uint64_t new_total_target = sum(targets_kbps);

    std::vector<std::uint64_t> bytes(targets_kbps.size(), 0);
    for (std::size_t i = 0; i < targets_kbps.size(); ++i)
    {
        if (targets_kbps[i] == 0)
        {
            continue; // never chosen again while its target is 0
        }
        const auto ideal_old =
            static_cast<std::int64_t>(m_targets_kbps[i] * total_bytes / old_total_target);
        const auto ideal_new =
            static_cast<std::int64_t>(targets_kbps[i] * total_bytes / new_total_target);
        const std::int64_t carried =
            ideal_new + (static_cast<std::int64_t>(m_bytes_assigned[i]) - ideal_old);
        // A tunnel far behind whose share shrank below its debt: forgive the rest of the debt.
        bytes[i] = carried > 0 ? static_cast<std::uint64_t>(carried) : 0;
    }
    return bytes;
}

const std::vector<std::uint64_t>& ProportionalSelector::BytesAssigned() const
{
    return m_bytes_assigned;
}

std::uint64_t ProportionalSelector::SelectTunnel(const Packet& packet)
{
    const std::uint64_t size = packet.m_size_bytes;
    // Start from a valid candidate, then let a later tunnel replace it only if strictly better:
    // that keeps the lowest index on ties.
    std::size_t best = m_first_eligible;
    for (std::size_t i = best + 1; i < m_targets_kbps.size(); ++i)
    {
        if (is_less_loaded(i, best, size))
        {
            best = i;
        }
    }
    m_bytes_assigned[best] += size;
    return best;
}

std::size_t ProportionalSelector::TunnelCount() const
{
    return m_targets_kbps.size();
}

// Why the comparison looks like this:
//
// - Normalized load. bytes_i / w_i is "how much of its share tunnel i has used". If every tunnel
//   had exactly its share, w_i·S/W bytes, all of them would read S/W. So the tunnel with the
//   lowest value is the one furthest behind its target, in proportion. Comparing absolute
//   headroom (target·t - bytes) instead would starve the small tunnels whenever input is below
//   the target sum (decision D10).
//
// - Look-ahead (+ size). Scoring the state after the packet, not before, makes a large packet
//   count more against a small-target tunnel: 1400 B moves a 2000 kbps tunnel's load 8 times as
//   far as a 16000 kbps tunnel's. Without it, a slightly-behind small tunnel could take a big
//   packet and overshoot. This is what gives the (N - 1)·L_max·w_i / W overshoot bound: the chosen
//   tunnel's (bytes_i + L) / w_i is at most the weighted mean (S + N·L) / W of all candidates.
//
// - Cross-multiplication. (x_a / w_a < x_b / w_b) is rewritten as (x_a·w_b < x_b·w_a), valid
//   because both weights are positive. No division and no floating point, so the result is exact
//   and identical on every run (tests assert exact sequences), and kbps never meet bytes: scaling
//   all targets by a constant changes nothing.
//
// - Zero target. Such a tunnel should get nothing, as if its load were infinite, so it is never
//   "less loaded". Multiplying by w_a = 0 would also yield false; the explicit check states it.
bool ProportionalSelector::is_less_loaded(std::size_t a, std::size_t b, std::uint64_t size) const
{
    if (m_targets_kbps[a] == 0)
    {
        return false;
    }
    return (m_bytes_assigned[a] + size) * m_targets_kbps[b] <
           (m_bytes_assigned[b] + size) * m_targets_kbps[a];
}
