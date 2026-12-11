#pragma once

#include "models/packet.h"

#include <cstdint>
#include <memory>

class ITunnelManager
{
  public:
    virtual ~ITunnelManager() = default;
    virtual void SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet) = 0;
};