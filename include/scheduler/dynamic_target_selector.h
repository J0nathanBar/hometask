#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"
#include "scheduler/proportional_selector.h"
#include "target_bitrate_helper/abstract/i_target_bitrate_helper.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// ProportionalSelector whose targets are re-read from a helper every refresh period (Step 3).
//
// The dispatcher calls Refresh() about every RefreshPeriod() (decision D13). Refresh() queries the
// helper; if the targets are unchanged nothing happens, so the byte counters keep going exactly as
// in Step 2. If they changed, ProportionalSelector::SetTargets carries each tunnel's deviation
// from its ideal share, in bytes, over to the new targets (decision D14, revised). The cumulative
// error is therefore bounded however often the targets change; resetting the counters instead
// handed the first packets of every window to the largest tunnel, a steady bias.
//
// A bad helper result (exception, empty, all zero, or a different tunnel count) makes Refresh()
// throw and leaves the current targets and counters untouched.
//
// Owns the helper, as the subclassing rule in dispatching_scheduler.h requires. Called only from
// the dispatcher thread (see ITunnelSelector), so the state is plain members.
class DynamicTargetSelector final : public ITunnelSelector
{
  public:
    static constexpr std::chrono::milliseconds DEFAULT_REFRESH_PERIOD{25};
    static constexpr std::chrono::hours MAX_REFRESH_PERIOD{1}; // keeps now() + period in range

    // Queries the helper once. Throws std::invalid_argument if the helper is null, the period is
    // not in (0, MAX_REFRESH_PERIOD], or the first targets are empty or all zero.
    explicit DynamicTargetSelector(
        std::shared_ptr<ITargetBitrateHelper> helper,
        std::chrono::steady_clock::duration refresh_period = DEFAULT_REFRESH_PERIOD);

    std::uint64_t SelectTunnel(const Packet& packet) override;
    std::size_t TunnelCount() const override;
    std::chrono::steady_clock::duration RefreshPeriod() const override;
    void Refresh() override;

    // The targets currently in use.
    const std::vector<std::uint64_t>& Targets() const;

  private:
    // Declaration order matters: the constructor's initializer list uses m_helper and
    // m_refresh_period to query m_targets_kbps, which then builds m_selector.
    std::shared_ptr<ITargetBitrateHelper> m_helper;
    std::chrono::steady_clock::duration m_refresh_period;
    std::vector<std::uint64_t> m_targets_kbps;
    ProportionalSelector m_selector;
};
