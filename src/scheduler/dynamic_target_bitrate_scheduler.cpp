#include "scheduler/dynamic_target_bitrate_scheduler.h"

#include <utility>

DynamicTargetBitrateScheduler::DynamicTargetBitrateScheduler(
    std::shared_ptr<ITunnelManager> tunnel_manager, std::shared_ptr<ITargetBitrateHelper> helper,
    std::chrono::steady_clock::duration refresh_period)
    : DispatchingScheduler(std::move(tunnel_manager), std::make_unique<DynamicTargetSelector>(
                                                          std::move(helper), refresh_period))
{
}
