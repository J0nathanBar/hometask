#include "scheduler/round_robin_scheduler.h"

#include <stdexcept>
#include <utility>

RoundRobinSelector::RoundRobinSelector(std::size_t tunnel_count) : m_tunnel_count(tunnel_count)
{
    if (m_tunnel_count == 0)
    {
        throw std::invalid_argument("RoundRobinSelector: tunnel_count must be > 0");
    }
}

std::uint64_t RoundRobinSelector::SelectTunnel(const Packet& /*packet*/)
{
    const std::size_t tunnel = m_next;
    m_next = (m_next + 1) % m_tunnel_count;
    return tunnel;
}

std::size_t RoundRobinSelector::TunnelCount() const
{
    return m_tunnel_count;
}

RoundRobinScheduler::RoundRobinScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                         std::size_t tunnel_count)
    : DispatchingScheduler(std::move(tunnel_manager),
                           std::make_unique<RoundRobinSelector>(tunnel_count))
{
}
