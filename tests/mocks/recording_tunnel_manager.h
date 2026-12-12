#pragma once

#include "models/packet.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Fake ITunnelManager that records every SendPacket call. Safe to call from any thread.
//
// Optional gate: after BlockSends(), each SendPacket marks "send started" and then waits until
// ReleaseSends() before recording. This lets tests hold the dispatcher inside a send so that
// the scheduler's state (queued packets, producer behavior) is known, without sleeps.
//
// The Wait* helpers take a timeout only so a broken scheduler fails the test instead of hanging
// it; tests never assert on how long anything took.
class RecordingTunnelManager : public ITunnelManager
{
  public:
    struct Record
    {
        std::uint64_t m_tunnel_id;
        std::shared_ptr<Packet> m_packet;
        std::thread::id m_thread_id;
    };

    void SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet) override
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        ++m_sends_started;
        m_cv.notify_all();
        m_cv.wait(lock, [this] { return !m_blocked; });
        m_records.push_back({tunnel_id, std::move(packet), std::this_thread::get_id()});
        m_cv.notify_all();
    }

    void BlockSends()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_blocked = true;
    }

    void ReleaseSends()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_blocked = false;
        }
        m_cv.notify_all();
    }

    // True once at least one SendPacket call has started (possibly blocked at the gate).
    bool WaitForSendStarted(std::chrono::milliseconds timeout = DEFAULT_TIMEOUT)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(lock, timeout, [this] { return m_sends_started > 0; });
    }

    // True once at least `count` sends have been recorded.
    bool WaitForRecords(std::size_t count, std::chrono::milliseconds timeout = DEFAULT_TIMEOUT)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(lock, timeout, [this, count] { return m_records.size() >= count; });
    }

    std::vector<Record> Records() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_records;
    }

  private:
    static constexpr std::chrono::milliseconds DEFAULT_TIMEOUT{5000};

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_blocked = false;
    std::size_t m_sends_started = 0;
    std::vector<Record> m_records;
};
