#pragma once

#include "scheduler/dispatching_scheduler.h"
#include "target_bitrate_helper/abstract/i_target_bitrate_helper.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <memory>

// Step 2 scheduler: a DispatchingScheduler that uses ProportionalSelector with fixed targets.
//
// The helper is queried once, in the constructor; the targets are copied into the selector and
// the helper is not kept (see the subclassing rule in dispatching_scheduler.h). The tunnel count
// is the size of the helper's vector. Lifecycle and threading are those of DispatchingScheduler.
class ConstTargetBitrateScheduler final : public DispatchingScheduler
{
  public:
    // Throws std::invalid_argument if a pointer is null or the targets are empty or all zero.
    ConstTargetBitrateScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                const std::shared_ptr<ITargetBitrateHelper>& helper);
};
