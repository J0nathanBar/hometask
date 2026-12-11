#pragma once

#include "models/packet.h"
#include "tunnel_manager/abstract/i_tunnel_manager.h"

#include <cstdint>
#include <gmock/gmock.h>
#include <memory>

class MockTunnelManager : public ITunnelManager
{
  public:
    MOCK_METHOD(void, SendPacket, (std::uint64_t tunnel_id, std::shared_ptr<Packet> packet),
                (override));
};
