#include "tunnel_manager/tunnel_manager.h"

#include "models/packet.h"

void TunnelManager::SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet)
{
    LOG_TRACE("TunnelManager: Sending packet {} through tunnel {}", packet->m_id, tunnel_id);
}