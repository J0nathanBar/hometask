#pragma once

#include "models/packet.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Fake ITunnelManager that records every SendPacket call. Safe to call from any thread; read
// Records() after the scheduler under test has been stopped.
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
        std::lock_guard<std::mutex> lock(m_mutex);
        m_records.push_back({tunnel_id, std::move(packet), std::this_thread::get_id()});
    }

    std::vector<Record> Records() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_records;
    }

  private:
    mutable std::mutex m_mutex;
    std::vector<Record> m_records;
};
