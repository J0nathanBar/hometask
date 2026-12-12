#include "scheduler/dynamic_target_selector.h"

#include "common/logger.h"

#include <stdexcept>
#include <string>
#include <utility>

// File-local: validates the constructor arguments and does the first query. Runs in the member
// initializer list, after m_helper and m_refresh_period (declared first) and before the members
// that depend on the targets.
static std::vector<std::uint64_t>
query_initial_targets(const std::shared_ptr<ITargetBitrateHelper>& helper,
                      std::chrono::steady_clock::duration refresh_period)
{
    if (!helper)
    {
        throw std::invalid_argument("DynamicTargetSelector: helper is null");
    }
    if (refresh_period <= std::chrono::steady_clock::duration::zero())
    {
        throw std::invalid_argument("DynamicTargetSelector: refresh period must be positive");
    }
    return helper->GetTargetBitrateKbps();
}

DynamicTargetSelector::DynamicTargetSelector(std::shared_ptr<ITargetBitrateHelper> helper,
                                             std::chrono::steady_clock::duration refresh_period)
    : m_helper(std::move(helper)), m_refresh_period(refresh_period),
      m_targets_kbps(query_initial_targets(m_helper, m_refresh_period)),
      m_selector(m_targets_kbps) // validates: throws if empty or all zero
{
    for (std::size_t i = 0; i < m_targets_kbps.size(); ++i)
    {
        LOG_INFO("DynamicTargetSelector: tunnel {} initial target {} kbps", i, m_targets_kbps[i]);
    }
}

std::uint64_t DynamicTargetSelector::SelectTunnel(const Packet& packet)
{
    return m_selector.SelectTunnel(packet);
}

std::size_t DynamicTargetSelector::TunnelCount() const
{
    return m_selector.TunnelCount();
}

std::chrono::steady_clock::duration DynamicTargetSelector::RefreshPeriod() const
{
    return m_refresh_period;
}

void DynamicTargetSelector::Refresh()
{
    std::vector<std::uint64_t> targets = m_helper->GetTargetBitrateKbps();
    if (targets == m_targets_kbps)
    {
        return; // unchanged: keep the counters (D14)
    }
    if (targets.size() != m_targets_kbps.size())
    {
        throw std::runtime_error("DynamicTargetSelector: helper returned " +
                                 std::to_string(targets.size()) + " targets, expected " +
                                 std::to_string(m_targets_kbps.size()));
    }
    // Build first: the constructor throws on empty or all-zero targets, leaving us unchanged.
    ProportionalSelector fresh(targets);
    m_selector = std::move(fresh);
    m_targets_kbps = std::move(targets);
    for (std::size_t i = 0; i < m_targets_kbps.size(); ++i)
    {
        LOG_DEBUG("DynamicTargetSelector: tunnel {} new target {} kbps", i, m_targets_kbps[i]);
    }
}

const std::vector<std::uint64_t>& DynamicTargetSelector::Targets() const
{
    return m_targets_kbps;
}
