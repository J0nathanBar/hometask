# Concurrent Real-Time Packet Scheduler (C++17)

> **📖 Please read the [Project Explanation](project_explanation.md) first to understand the system architecture and data flow before diving into this implementation guide.**

Implement a concurrent real-time packet scheduler in 3 steps. Packets arrive at a high rate and must be scheduled across four output tunnels, adapting to different target bitrate scenarios.

**Time Expectation: 2-4 hours. It's okay not to finish all steps - do your best within the given time.**


## Implementation Steps

### Step 1: Round Robin Scheduler
- Implement `round_robin_scheduler.h/.cpp` for round robin packet distribution across all tunnels (through the tunnel_manager)
- Distribute packets sequentially across tunnels 0, 1, 2, 3, 0, 1, 2, 3, ...
- Focus on basic load balancing and simple packet distribution
- No bitrate awareness required - just cycle through tunnels in order

### Step 2: Scheduler for Const Different Target Bitrate  
- Implement `const_target_bitrate_scheduler.h/.cpp`, which manages distinct target bitrates for each tunnel.
- The scheduler queries `const_target_bitrate.cpp` to obtain the target bitrate for each tunnel (e.g., 2000, 4000, 8000, 16000 kbps).
- Implement proportional distribution based on target ratios

### Step 3: Scheduler for Random Target Bitrate
- Implement `dynamic_target_bitrate_scheduler.h/.cpp`, which manages dynamic target bitrates for each tunnel.
- Target bitrates change randomly within 1000-10000 kbps range
- **You need to query the helper target bitrate every 25 ms** (`random_target_bitrate.cpp`)
- Adapt to changing targets while maintaining performance

## input packets
- 0 to 1500 packets per second.
- Each packet size is between 100 to 1200 bytes.
- Each packet has `id` (unique).

## tunnels and bitrate targets
- There are 4 tunnels (IDs 0..3).
- A helper `get_target_bitrate()` returns a 4-length vector of integers (kbps).
- Target bitrates depend on the implementation step being tested.

## scheduling goal
- **Best-effort balancing** so each tunnel receives traffic close to its requested bitrate over the requested time.
- **Never hold or drop packets** - all packets must be processed and sent.
- If perfect matching is not possible due to packet size/timing/arrival patterns, aim for the closest feasible approximation.

## constraints & expectations
- Concurrency:
  - Multiple producers enqueue concurrently.
  - A real-time dispatcher loop pulls and sends packets continuously.
  - **Tunnel manager access is single-threaded only.**
- Performance:
  - Sustain up to 1500 packets/sec with minimal contention.
- Dependencies:
  - Can use as many 3rd-party common libraries and helper functions as needed.

## Focus Areas
- Real-time operation with minimal packet delay.
- Minimize CPU usage.
- Packet allocation strategy: smooth distribution to closely match each tunnel’s requested bitrate.

## Step 4: Technical Walkthrough (Mandatory)

Submit a human-readable `SOLUTION.md` alongside your code. Write it for another senior C++ engineer who has not seen your implementation. Keep it concise and specific to your solution.

Cover the following:

1. **Architecture and data flow:** Describe how packets move from producers to the scheduler and tunnel manager. Include a simple architecture or data-flow diagram.
2. **Scheduling decisions:** Explain the algorithm(s) you implemented, why you chose them, and their trade-offs. Explain any incomplete steps.
3. **Concurrency and lifecycle:** Explain thread ownership, synchronization, queue behavior, startup/shutdown, and how pending packets are handled.
4. **Correctness and validation:** Describe the tests you ran and what they demonstrate about distribution, packet loss/duplication, and concurrent producers. Include actual results where available.
5. **Performance:** Explain likely bottlenecks, CPU behavior, and latency considerations. Distinguish measured results from expectations.
6. **Limitations:** Identify known issues, assumptions, and what you would improve with more time.

Reference specific classes, functions, or code paths in your implementation. We care more about clear engineering reasoning than document length. Generic explanations or claims unsupported by the code/tests are not useful.

AI tools are allowed for both implementation and documentation, but you must understand and be prepared to explain and defend every technical decision in your submission during a follow-up discussion.
