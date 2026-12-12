#pragma once

#include "models/packet.h"

#include <chrono>
#include <cstddef>
#include <cstdint>

// Tunnel-selection policy used by DispatchingScheduler.
//
// Threading: a selector is owned by one DispatchingScheduler and is only ever called from its
// dispatcher thread, so implementations need no synchronization.
class ITunnelSelector
{
  public:
    virtual ~ITunnelSelector() = default;

    // Returns the tunnel id for this packet, in the range [0, TunnelCount()).
    virtual std::uint64_t SelectTunnel(const Packet& packet) = 0;

    // Number of tunnels this selector distributes over. Must be > 0 and constant.
    virtual std::size_t TunnelCount() const = 0;

    // How often the dispatcher calls Refresh(). Zero (the default) means never. Read once, when
    // the dispatcher thread starts. Must be small enough that steady_clock::now() + period does
    // not overflow (DynamicTargetSelector allows at most an hour).
    virtual std::chrono::steady_clock::duration RefreshPeriod() const
    {
        return std::chrono::steady_clock::duration::zero();
    }

    // Called on the dispatcher thread at the first batch boundary after each RefreshPeriod()
    // deadline, also when no packets arrive. A long batch (backlog or slow sends) delays it. May
    // throw: the dispatcher logs it, counts it and keeps the selector in use, so an implementation
    // should leave its state unchanged when it throws.
    virtual void Refresh() {}
};
