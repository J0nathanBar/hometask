# Project Explanation

## Overview

This project implements a **concurrent real-time packet scheduler** that handles high-rate packet generation and distribution across multiple output tunnels while adapting to dynamically changing target bitrates.

## Data Flow

```
[multiple Packet Generators] → [Scheduler] → [Tunnel Manager] → [Tunnels 0-3] (tunnels are not exists in the setup)
                                    ↑
                          [Target Bitrate Helper]
```

1. **Packet Generation**: Multiple threads generate packets at high rates
2. **Enqueue**: Packets are enqueued to the scheduler
3. **Scheduling**: Scheduler balances packets across tunnels based on target bitrates via tunnel manager
4. **Tunnel Manager**: acts as sink for packets
5. **Target Bitrate Helper**: gives tunnel desired bitrate

## Interfaces

### Scheduler

```cpp
class IScheduler
{
    // Scheduler receives packets, decides what tunnel should be used for sending the packet,
    // and forwards it to the TunnelManager with the chosen tunnel ID.
    virtual void Enqueue(std::shared_ptr<Packet> packet) = 0;
    // Your task will be to provide concrete implementations of IScheduler, depending on the scheduling strategy required.
};
```

### Tunnel Manager (Mock Sink)

```cpp
class ITunnelManager
{
    virtual void SendPacket(std::uint64_t tunnel_id, std::shared_ptr<Packet> packet) = 0;
};
```

### Target Bitrate Helper

```cpp
class ITargetBitrateHelper
{
    // Returns a list of target bitrates in kbps, one value for each tunnel.
    virtual std::vector<int> GetTargetBitrateKbps() = 0;
};
```
**Available Implementations for Target Bitrate Helper:**

- **`ConstTargetBitrate`**: Assigns fixed bitrates per tunnel (e.g., 2000, 4000, 8000, 16000 kbps)  
- **`RandomTargetBitrate`**: Assigns a random bitrate within a specified range (1000–10,000 kbps)  


### Packet Generator Manager

- Holds and manages multiple packet generators.
- Each packet generator can produce packets with different sizes and at different generation rates/frequencies.

### Packet Generator

```cpp
class IPacketGenerator
{
    virtual void Start() = 0;
    virtual void Stop() = 0;
};
```

## Configuration

**Configuration Structure:**

```yaml
# Actual configuration from configs/default.yaml
global:
  simulation_time: 20

packet_generator:
  - type: "random"
    var:
      rate_mean: 1200.0
      rate_std: 300.0
      size_mean: 600.0
      size_std: 120.0
      min_size: 64
      max_size: 1400
  - type: "random"
    var:
      rate_mean: 800.0
      rate_std: 150.0
      size_mean: 500.0
      size_std: 100.0
      min_size: 32
      max_size: 1000

logging:
  level: "trace"
  debug_print_frequency: 1000
```
