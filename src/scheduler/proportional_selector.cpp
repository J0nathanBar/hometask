#include "scheduler/proportional_selector.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

ProportionalSelector::ProportionalSelector(std::vector<std::uint64_t> targets_kbps)
    : m_targets_kbps(std::move(targets_kbps)), m_bytes_assigned(m_targets_kbps.size(), 0)
{
    if (m_targets_kbps.empty())
    {
        throw std::invalid_argument("ProportionalSelector: targets are empty");
    }
    const bool all_zero = std::all_of(m_targets_kbps.begin(), m_targets_kbps.end(),
                                      [](std::uint64_t target) { return target == 0; });
    if (all_zero)
    {
        throw std::invalid_argument("ProportionalSelector: all targets are zero");
    }
}

std::uint64_t ProportionalSelector::SelectTunnel(const Packet& packet)
{
    const std::uint64_t size = packet.m_size_bytes;
    std::size_t best = m_targets_kbps.size(); // none yet
    for (std::size_t i = 0; i < m_targets_kbps.size(); ++i)
    {
        if (m_targets_kbps[i] == 0)
        {
            continue;
        }
        // (bytes_i + size) / target_i < (bytes_best + size) / target_best, cross-multiplied.
        // Strict '<' keeps the lowest index on ties.
        if (best == m_targets_kbps.size() ||
            (m_bytes_assigned[i] + size) * m_targets_kbps[best] <
                (m_bytes_assigned[best] + size) * m_targets_kbps[i])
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
