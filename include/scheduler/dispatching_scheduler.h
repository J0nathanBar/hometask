#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_scheduler.h"
#include "scheduler/abstract/i_tunnel_selector.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// Counters collected by DispatchingScheduler. Read them through GetStats() after Stop().
struct DispatchStats
{
    std::uint64_t m_enqueued = 0;         // accepted by Enqueue
    std::uint64_t m_rejected = 0;         // refused by Enqueue (null packet, or after Stop)
    std::uint64_t m_sent = 0;             // SendPacket returned normally
    std::uint64_t m_send_failures = 0;    // selector or SendPacket threw, or invalid tunnel id
    std::uint64_t m_undelivered = 0;      // still queued when Stop ran without Start
    std::uint64_t m_refresh_failures = 0; // ITunnelSelector::Refresh threw; old state kept
    std::vector<std::uint64_t> m_packets_per_tunnel;
    std::vector<std::uint64_t> m_bytes_per_tunnel;
};

// Multi-producer scheduler with a single dispatcher thread.
//
// Producers call Enqueue concurrently; packets go into an unbounded FIFO protected by a mutex.
// One dispatcher thread swaps the whole FIFO out under the lock, then, with the lock released,
// asks the ITunnelSelector for a tunnel and calls ITunnelManager::SendPacket for each packet.
// SendPacket and the selector are therefore only ever used from the dispatcher thread.
//
// Periodic refresh: if the selector's RefreshPeriod() is non-zero, the dispatcher sleeps with
// wait_until(next refresh) instead of an untimed wait, and calls ITunnelSelector::Refresh() on its
// own thread at the first batch boundary after the deadline: before sending the batch it just
// took, also when the queue is idle. A long batch delays the refresh until it is sent. Missed
// deadlines are skipped, not replayed. A throwing Refresh() is logged and counted in
// DispatchStats::m_refresh_failures; dispatching continues.
//
// Lifecycle: construct, Start(), Enqueue..., Stop(). Stop() drains every queued packet before
// joining, so nothing is dropped. Stop() is idempotent and is also called by the destructor.
// Start() and Stop() must not be called concurrently with each other.
//
// Preconditions:
// - Enqueue after Stop() is a caller bug: the packet is rejected, logged at ERROR and counted
//   in DispatchStats::m_rejected.
// - Enqueue before Start() is fine: the packet is sent once Start() runs. If Stop() runs without
//   Start(), queued packets are not sent (that would break the single-thread rule); they are
//   logged at ERROR and counted in DispatchStats::m_undelivered.
//
// Subclassing rule: a subclass must not own state that the dispatcher thread uses. The base
// destructor stops and joins the dispatcher only after the subclass's members are destroyed,
// so such state would be used after free. Put per-policy state (e.g. a target-bitrate helper)
// in the ITunnelSelector: the base owns it and destroys it after the join. Concrete
// schedulers should be `final` and only forward constructor arguments.
class DispatchingScheduler : public IScheduler
{
  public:
    // Throws std::invalid_argument if either pointer is null or the selector has zero tunnels.
    DispatchingScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                         std::unique_ptr<ITunnelSelector> selector);
    ~DispatchingScheduler() override;

    DispatchingScheduler(const DispatchingScheduler&) = delete;
    DispatchingScheduler& operator=(const DispatchingScheduler&) = delete;
    DispatchingScheduler(DispatchingScheduler&&) = delete;
    DispatchingScheduler& operator=(DispatchingScheduler&&) = delete;

    void Enqueue(std::shared_ptr<Packet> packet) override;

    // Starts the dispatcher thread. A second call, or a call after Stop(), is ignored.
    void Start();

    // Stops accepting packets, sends everything still queued, and joins the dispatcher.
    void Stop();

    // Only valid after Stop() returned: dispatcher-side counters are not synchronized while the
    // dispatcher runs; the join in Stop() makes them visible.
    DispatchStats GetStats() const;

  private:
    using Clock = std::chrono::steady_clock;

    void dispatch_loop();
    // Blocks until packets are queued, Stop() was called, or `deadline` (if any) passes, then
    // swaps the whole queue into `batch` (possibly empty after a timeout). Returns false once
    // stopping and the queue is fully drained: the dispatcher should exit.
    bool take_batch(std::deque<std::shared_ptr<Packet>>& batch,
                    std::optional<Clock::time_point> deadline);
    // Calls try_refresh() if `next_refresh` has passed, then advances it by `period`, skipping
    // missed ticks.
    void refresh_if_due(Clock::time_point& next_refresh, Clock::duration period);
    void try_refresh();
    void send_one(std::shared_ptr<Packet> packet);
    void log_summary() const;

    std::shared_ptr<ITunnelManager> m_tunnel_manager;
    std::unique_ptr<ITunnelSelector> m_selector;

    // Guarded by m_mutex.
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<std::shared_ptr<Packet>> m_queue;
    bool m_started = false;
    bool m_stopping = false;
    std::uint64_t m_enqueued = 0;
    std::uint64_t m_rejected = 0;
    std::uint64_t m_undelivered = 0;

    // Written only by the dispatcher thread (or by Stop() after the join).
    std::uint64_t m_sent = 0;
    std::uint64_t m_send_failures = 0;
    std::uint64_t m_refresh_failures = 0;
    std::vector<std::uint64_t> m_packets_per_tunnel;
    std::vector<std::uint64_t> m_bytes_per_tunnel;

    // Only touched by Start() / Stop(), which are not called concurrently.
    std::thread m_thread;
    bool m_stopped = false;
};
