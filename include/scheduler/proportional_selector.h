#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Splits bytes across tunnels in proportion to their targets.
//
// Each packet goes to the tunnel with the lowest (bytes_assigned + packet_size) / target, i.e.
// the tunnel that would be least loaded relative to its target after taking this packet. Ties go
// to the lowest index; a tunnel with target 0 is never chosen.
//
// Guarantee: after every packet, tunnel i's bytes exceed its ideal share target_i / sum(targets)
// of all bytes by at most (N - 1) * max_packet_size * target_i / sum(targets).
//
// Comparisons use exact integer cross-multiplication, so only the ratios of the targets matter
// (kbps and bytes are never converted). The products overflow after about 2^64 / max_target
// bytes on one tunnel: about 1.15e15 bytes at 16000 kbps. Assumes targets up to about 1e6 kbps;
// larger values are accepted but shorten that horizon (not guarded, by decision).
//
// Bytes are charged when the tunnel is chosen, before SendPacket runs; if a send fails, the
// selector still counts those bytes.
//
// Called only from the dispatcher thread (see ITunnelSelector), so the state is plain members.
class ProportionalSelector final : public ITunnelSelector
{
  public:
    // Throws std::invalid_argument if targets_kbps is empty or all zero.
    explicit ProportionalSelector(std::vector<std::uint64_t> targets_kbps);

    std::uint64_t SelectTunnel(const Packet& packet) override;
    std::size_t TunnelCount() const override;

  private:
    std::vector<std::uint64_t> m_targets_kbps;
    std::vector<std::uint64_t> m_bytes_assigned;
};
