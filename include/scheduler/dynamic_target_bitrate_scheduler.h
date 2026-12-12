#pragma once

#include "scheduler/dispatching_scheduler.h"
#include "scheduler/dynamic_target_selector.h"
#include "target_bitrate_helper/abstract/i_target_bitrate_helper.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <chrono>
#include <memory>

// Step 3 scheduler: a DispatchingScheduler that uses DynamicTargetSelector.
//
// The helper is queried once in the constructor and then by the dispatcher thread every
// refresh_period (25 ms by default), so the helper is only ever called from one thread at a time.
// The selector owns the helper (see the subclassing rule in dispatching_scheduler.h). Lifecycle
// and threading are those of DispatchingScheduler.
class DynamicTargetBitrateScheduler final : public DispatchingScheduler
{
  public:
    // Throws std::invalid_argument if a pointer is null, the period is not in
    // (0, DynamicTargetSelector::MAX_REFRESH_PERIOD], or the first targets are empty or all zero.
    DynamicTargetBitrateScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                  std::shared_ptr<ITargetBitrateHelper> helper,
                                  std::chrono::steady_clock::duration refresh_period =
                                      DynamicTargetSelector::DEFAULT_REFRESH_PERIOD);
};
