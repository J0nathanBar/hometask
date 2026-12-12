#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"
#include "scheduler/dispatching_scheduler.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <cstddef>
#include <cstdint>
#include <memory>

// Cycles tunnels 0, 1, ..., N-1, 0, 1, ... in dispatch order, ignoring packet size.
// Called only from the dispatcher thread (see ITunnelSelector), so the counter is a plain member.
class RoundRobinSelector : public ITunnelSelector
{
  public:
    // Throws std::invalid_argument if tunnel_count is 0.
    explicit RoundRobinSelector(std::size_t tunnel_count);

    std::uint64_t SelectTunnel(const Packet& packet) override;
    std::size_t TunnelCount() const override;

  private:
    std::size_t m_tunnel_count;
    std::size_t m_next = 0;
};

// Step 1 scheduler: a DispatchingScheduler that uses RoundRobinSelector.
// Lifecycle and threading are those of DispatchingScheduler (Start / Enqueue / Stop).
class RoundRobinScheduler final : public DispatchingScheduler
{
  public:
    static constexpr std::size_t DEFAULT_TUNNEL_COUNT = 4;

    explicit RoundRobinScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                 std::size_t tunnel_count = DEFAULT_TUNNEL_COUNT);
};
