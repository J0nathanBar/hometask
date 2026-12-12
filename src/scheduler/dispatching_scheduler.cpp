#include "scheduler/dispatching_scheduler.h"

#include "common/logger.h"

#include <chrono>
#include <exception>
#include <stdexcept>
#include <utility>

DispatchingScheduler::DispatchingScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                           std::unique_ptr<ITunnelSelector> selector)
    : m_tunnel_manager(std::move(tunnel_manager)), m_selector(std::move(selector))
{
    if (!m_tunnel_manager)
    {
        throw std::invalid_argument("DispatchingScheduler: tunnel_manager is null");
    }
    if (!m_selector)
    {
        throw std::invalid_argument("DispatchingScheduler: selector is null");
    }
    const std::size_t tunnel_count = m_selector->TunnelCount();
    if (tunnel_count == 0)
    {
        throw std::invalid_argument("DispatchingScheduler: selector has zero tunnels");
    }
    m_packets_per_tunnel.assign(tunnel_count, 0);
    m_bytes_per_tunnel.assign(tunnel_count, 0);
}

DispatchingScheduler::~DispatchingScheduler()
{
    Stop();
}

void DispatchingScheduler::Enqueue(std::shared_ptr<Packet> packet)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!packet || m_stopping)
        {
            ++m_rejected;
            LOG_ERROR("DispatchingScheduler: rejected {} packet (total rejected {})",
                      packet ? "late" : "null", m_rejected);
            return;
        }
        m_queue.push_back(std::move(packet));
        ++m_enqueued;
    }
    // Notify after unlocking so the woken dispatcher does not immediately block on m_mutex.
    m_cv.notify_one();
}

void DispatchingScheduler::Start()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_started || m_stopping)
        {
            LOG_WARN("DispatchingScheduler: Start ignored (already started or stopped)");
            return;
        }
        m_started = true;
    }
    m_thread = std::thread(&DispatchingScheduler::dispatch_loop, this);
    LOG_INFO("DispatchingScheduler: dispatcher started with {} tunnels", m_selector->TunnelCount());
}

void DispatchingScheduler::Stop()
{
    if (m_stopped)
    {
        return;
    }
    m_stopped = true;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = true;
    }
    m_cv.notify_one();

    if (m_thread.joinable())
    {
        // The dispatcher exits only once the queue is empty, so this drains everything.
        m_thread.join();
    }
    else
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_undelivered = m_queue.size();
        m_queue.clear();
        if (m_undelivered > 0)
        {
            LOG_ERROR("DispatchingScheduler: stopped without Start, {} packets undelivered",
                      m_undelivered);
        }
    }

    log_summary();
}

DispatchStats DispatchingScheduler::GetStats() const
{
    DispatchStats stats;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        stats.m_enqueued = m_enqueued;
        stats.m_rejected = m_rejected;
        stats.m_undelivered = m_undelivered;
    }
    stats.m_sent = m_sent;
    stats.m_send_failures = m_send_failures;
    stats.m_refresh_failures = m_refresh_failures;
    stats.m_packets_per_tunnel = m_packets_per_tunnel;
    stats.m_bytes_per_tunnel = m_bytes_per_tunnel;
    return stats;
}

void DispatchingScheduler::dispatch_loop()
{
    const Clock::duration period = m_selector->RefreshPeriod();
    const bool periodic = period > Clock::duration::zero();
    Clock::time_point next_refresh = Clock::now() + period;

    std::deque<std::shared_ptr<Packet>> batch;
    while (
        take_batch(batch, periodic ? std::optional<Clock::time_point>(next_refresh) : std::nullopt))
    {
        if (periodic)
        {
            refresh_if_due(next_refresh, period); // before the batch, so it uses fresh targets
        }
        for (auto& packet : batch)
        {
            send_one(std::move(packet));
        }
        batch.clear();
    }
}

bool DispatchingScheduler::take_batch(std::deque<std::shared_ptr<Packet>>& batch,
                                      std::optional<Clock::time_point> deadline)
{
    std::unique_lock<std::mutex> lock(m_mutex);
    const auto ready = [this] { return m_stopping || !m_queue.empty(); };
    if (deadline)
    {
        m_cv.wait_until(lock, *deadline, ready); // may time out with nothing queued
    }
    else
    {
        m_cv.wait(lock, ready);
    }
    if (m_stopping && m_queue.empty())
    {
        return false; // stopping and fully drained
    }
    batch.swap(m_queue);
    return true;
}

void DispatchingScheduler::refresh_if_due(Clock::time_point& next_refresh, Clock::duration period)
{
    const Clock::time_point now = Clock::now();
    if (now < next_refresh)
    {
        return;
    }
    try_refresh();
    // Keep a fixed cadence; if we fell a whole period behind, skip the missed ticks.
    next_refresh += period;
    if (next_refresh <= now)
    {
        next_refresh = now + period;
    }
}

void DispatchingScheduler::try_refresh()
{
    try
    {
        m_selector->Refresh();
    }
    catch (const std::exception& e)
    {
        ++m_refresh_failures;
        LOG_ERROR("DispatchingScheduler: selector refresh failed: {}", e.what());
    }
    catch (...)
    {
        ++m_refresh_failures;
        LOG_ERROR("DispatchingScheduler: selector refresh failed with unknown exception");
    }
}

void DispatchingScheduler::send_one(std::shared_ptr<Packet> packet)
{
    const std::size_t size_bytes = packet->m_size_bytes;
    try
    {
        const std::uint64_t tunnel_id = m_selector->SelectTunnel(*packet);
        if (tunnel_id >= m_packets_per_tunnel.size())
        {
            ++m_send_failures;
            LOG_ERROR("DispatchingScheduler: selector returned invalid tunnel {}", tunnel_id);
            return;
        }
        m_tunnel_manager->SendPacket(tunnel_id, std::move(packet));
        ++m_sent;
        ++m_packets_per_tunnel[tunnel_id];
        m_bytes_per_tunnel[tunnel_id] += size_bytes;
    }
    catch (const std::exception& e)
    {
        ++m_send_failures;
        LOG_ERROR("DispatchingScheduler: send failed: {}", e.what());
    }
    catch (...)
    {
        ++m_send_failures;
        LOG_ERROR("DispatchingScheduler: send failed with unknown exception");
    }
}

void DispatchingScheduler::log_summary() const
{
    const DispatchStats stats = GetStats();
    LOG_INFO("DispatchingScheduler: enqueued={} sent={} send_failures={} rejected={} "
             "undelivered={} refresh_failures={}",
             stats.m_enqueued, stats.m_sent, stats.m_send_failures, stats.m_rejected,
             stats.m_undelivered, stats.m_refresh_failures);
    for (std::size_t i = 0; i < stats.m_packets_per_tunnel.size(); ++i)
    {
        LOG_INFO("DispatchingScheduler: tunnel {} packets={} bytes={}", i,
                 stats.m_packets_per_tunnel[i], stats.m_bytes_per_tunnel[i]);
    }
}
