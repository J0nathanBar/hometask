#pragma once

#include "models/packet.h"
#include "scheduler/abstract/i_tunnel_selector.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Splits bytes across tunnels in proportion to their targets.
//
// Weights: tunnel i's target w_i, as given (kbps). Only ratios matter: tunnel i should carry the
// share w_i / W of all bytes, where W = sum of targets. With 2000/4000/8000/16000 kbps the shares
// are 1/15, 2/15, 4/15, 8/15.
//
// Rule: each packet of size L goes to the tunnel with the lowest (bytes_i + L) / w_i, i.e. the
// tunnel whose normalized load would be lowest *after* taking the packet. Ties go to the lowest
// index; a tunnel with target 0 is never chosen. See is_less_loaded() for why the formula is
// shaped this way, and SOLUTION.md for the proof and a worked example.
//
// Guarantee, after every packet, with L_max the largest packet size and N the tunnel count:
//   tunnel i is over its ideal share  w_i·S/W  by at most (N - 1)·L_max·w_i / W bytes,
//   and under it by at most (N - 1)·L_max·(W - w_i) / W bytes   (S = all bytes so far).
//
// Limits (decision D12): the integer products overflow after about 2^64 / max_target bytes on one
// tunnel, about 1.15e15 bytes at 16000 kbps; targets up to about 1e6 kbps are assumed, not
// checked. Bytes are charged when the tunnel is chosen, before SendPacket runs, so a failed send
// still counts.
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
    // True if tunnel a would be strictly less loaded than tunnel b after taking `size` bytes:
    //   (bytes_a + size) / w_a  <  (bytes_b + size) / w_b.
    // Precondition: w_b > 0. Returns false if w_a == 0.
    bool is_less_loaded(std::size_t a, std::size_t b, std::uint64_t size) const;

    std::vector<std::uint64_t> m_targets_kbps;
    std::vector<std::uint64_t> m_bytes_assigned;
    std::size_t m_first_eligible = 0; // lowest index with a non-zero target
};
