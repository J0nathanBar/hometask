#pragma once

#include "common/logger.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

class TunnelManager : public ITunnelManager
{
  public:
    TunnelManager() = default;
    ~TunnelManager() override = default;

    void SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet) override;
};