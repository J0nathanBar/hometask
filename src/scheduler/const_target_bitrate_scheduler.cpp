#include "scheduler/const_target_bitrate_scheduler.h"

#include "common/logger.h"
#include "scheduler/proportional_selector.h"

#include <cstddef>
#include <stdexcept>
#include <utility>

// File-local: queries the helper once and builds the selector, before the base is constructed.
static std::unique_ptr<ITunnelSelector>
make_selector(const std::shared_ptr<ITargetBitrateHelper>& helper)
{
    if (!helper)
    {
        throw std::invalid_argument("ConstTargetBitrateScheduler: helper is null");
    }
    auto targets = helper->GetTargetBitrateKbps();
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        LOG_INFO("ConstTargetBitrateScheduler: tunnel {} target {} kbps", i, targets[i]);
    }
    return std::make_unique<ProportionalSelector>(std::move(targets));
}

ConstTargetBitrateScheduler::ConstTargetBitrateScheduler(
    std::shared_ptr<ITunnelManager> tunnel_manager,
    const std::shared_ptr<ITargetBitrateHelper>& helper)
    : DispatchingScheduler(std::move(tunnel_manager), make_selector(helper))
{
}
