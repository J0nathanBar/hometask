# Step 2 plan: Const Target Bitrate Scheduler

## Context

Step 2 of `docs/tasks_overview.md`: spread packets over the 4 tunnels in proportion to the
`ConstTargetBitrate` targets (2000/4000/8000/16000 kbps → 1:2:4:8). Packets must never be held or
dropped. Step 1 already built the shared machinery: `DispatchingScheduler`
(`include/scheduler/dispatching_scheduler.h`) owns the MPSC queue, the single dispatcher thread and
the lifecycle, and it delegates the choice of tunnel to an `ITunnelSelector`
(`include/scheduler/abstract/i_tunnel_selector.h`). So Step 2 is a new selector plus a thin
`final` scheduler that forwards constructor arguments, following the same pattern as
`RoundRobinScheduler`.

The queue stays FIFO: packets are sent in arrival order and only the tunnel choice changes.

## Decisions (user, 2026-12-12; to be recorded in NOTES.md as D10/D11)

- **D10 metric: lowest sent/target ratio, with look-ahead.** For each packet, send to
  `argmin_i (bytes_sent_i + size) / target_i`. This is the user's "push to the most available
  tunnel" idea, with load normalized by target.
  - Rejected: max absolute headroom (`target*t - sent`). At about 12 Mbps of measured input
    against 30 Mbps of targets it water-fills: tunnels 0 and 1 get nothing, and 2 and 3 split
    2:10. Above target, the surplus spreads evenly instead of in proportion. It also needs a
    clock.
  - Rejected: smooth weighted RR. It counts packets, not bytes, and sizes vary from 32 to 1400 B.
  - Resolves open question 4 for Step 2. Open question 8 (absolute vs ratio) is resolved as
    ratio.
- **D11 wiring:** main hard-codes `ConstTargetBitrateScheduler` + `ConstTargetBitrate`, as D9
  did for RR. RR stays covered by its tests.

### Defaults to note in NOTES.md (not separate choices)
- Comparison by integer cross-multiplication: `(s_i+L)*t_j < (s_j+L)*t_i`, so results are exact
  and deterministic, with no floating point. Units cancel, so kbps and bytes are never
  converted. Overflow happens only past ~1e15 bytes per tunnel (years at this rate); document
  it.
- Ties go to the lowest tunnel index.
- A tunnel whose target is 0 is never chosen. An empty target vector, or one that is all zeros,
  throws `std::invalid_argument`.
- Tunnel count = `targets.size()` (D7: the helper's vector is indexed by tunnel).
- The helper is queried **once**, in the scheduler's constructor, and the targets are passed to
  the selector by value. The scheduler keeps no helper member (R1 subclassing rule).
- Byte counters are cumulative, since the targets never change in Step 2. Step 3 will need a
  reset or decay when the targets change. Note it for the Step 3 plan; out of scope here.

## Design

`include/scheduler/proportional_selector.h` + `src/scheduler/proportional_selector.cpp` live in a
separate file because Step 3 will reuse them:

```cpp
class ProportionalSelector final : public ITunnelSelector {
  public:
    explicit ProportionalSelector(std::vector<std::uint64_t> targets_kbps); // throws
    std::uint64_t SelectTunnel(const Packet& packet) override; // argmin, then bytes += size
    std::size_t TunnelCount() const override;
  private:
    std::vector<std::uint64_t> m_targets_kbps;
    std::vector<std::uint64_t> m_bytes_assigned;   // dispatcher thread only (D3), plain
};
```

`include/scheduler/const_target_bitrate_scheduler.h` + `src/scheduler/const_target_bitrate_scheduler.cpp`:

```cpp
class ConstTargetBitrateScheduler final : public DispatchingScheduler {
  public:
    ConstTargetBitrateScheduler(std::shared_ptr<ITunnelManager> tunnel_manager,
                                const std::shared_ptr<ITargetBitrateHelper>& helper); // throws on null
};
```
A file-local `make_selector(helper)` checks for null, calls `GetTargetBitrateKbps()` once, and
returns `std::make_unique<ProportionalSelector>(...)`.

Both .cpp files go into `CORE_SRC_FILES` in `src/CMakeLists.txt`. The strict-warnings glob picks
them up automatically.

**Smoothness guarantee to state in SOLUTION.md and test.** If tunnel i is chosen, then
`(s_i+L)/w_i ≤ (S+N·L)/W`. So after every packet, tunnel i's overshoot over its ideal share
`w_i·S/W` is at most `(N-1)·L_max·w_i/W`, which is under 1.6 × L_max for tunnel 3. Every prefix of
the stream stays within about one packet of the target split, not just the long-run average.

## Implementation order (one concern per commit; pre-commit hook must pass)

0. `git checkout -b step2-const-target-bitrate step1-round-robin`. Copy this plan to
   `plans/step2_const_target_bitrate.md` and add D10/D11 and the defaults to NOTES.md.
1. `ProportionalSelector` + `tests/components/scheduler/proportional_selector_tests.cpp` +
   CMake entry.
2. `tests/mocks/mock_target_bitrate_helper.h` (gmock, new file) + `ConstTargetBitrateScheduler`
   + `tests/components/scheduler/const_target_bitrate_scheduler_tests.cpp` + CMake entry.
3. Wire into `src/main.cpp`: replace `RoundRobinScheduler` with
   `ConstTargetBitrateScheduler(tunnel_manager, std::make_shared<ConstTargetBitrate>())`.
4. Run the binary and TSan, then record the Step 2 results in NOTES.md. Run the `qa-auditor`
   agent and the `cpp-reviewer` agent on the diff.

## Tests (deterministic, no sleeps or timing assertions)

Selector (no threads):
- The constructor throws on an empty vector and on an all-zero vector.
- Equal sizes with targets 1:2:4:8: the first 15 packets give exactly 1/2/4/8 per tunnel, and
  every multiple of 15 does the same.
- A tie goes to the lowest index (equal targets give 0,1,2,3).
- A zero-target tunnel is never chosen.
- Mixed sizes (deterministic pattern over 32–1400 B, 100k packets): after **every** packet, each
  tunnel's overshoot is ≤ `(N-1)·L_max·w_i/W`. The final byte shares are within 0.1% of 1:2:4:8.
- Real `ConstTargetBitrate` (read-only use) gives a 1:2:4:8 byte split.

Scheduler (with `RecordingTunnelManager` + `MockTargetBitrateHelper`):
- The helper is called exactly once (`EXPECT_CALL(...).Times(1)`).
- A null helper throws, and an empty target vector throws.
- 8 concurrent producers × 2500 packets: every packet is sent exactly once (checked by pointer),
  every `SendPacket` runs on one non-producer thread, and the byte split meets the bound above.
  The arrival order across producers varies, but the bound holds for any order.

## Verification

- `./scripts/build_and_test_linux.sh`: all tests pass, plus 50 shuffled repeats of
  `--gtest_filter='*Proportional*:*ConstTarget*'`.
- TSan, using the command in NOTES.md (`setarch -R`): scheduler tests ×20 plus a full
  `interview-scheduler` run, expecting 0 reports.
- `./build/src/interview-scheduler` from the repo root, 20 s: enqueued == sent, failures,
  rejected and undelivered all 0, and per-tunnel bytes in the ratio 1:2:4:8 (measured, one run).
  Record the results in NOTES.md, labelled as measured.
- `./scripts/lint_linux.sh` runs clean through the pre-commit hook.
