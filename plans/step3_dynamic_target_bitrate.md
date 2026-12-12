# Step 3: DynamicTargetBitrateScheduler

## Context
Step 3 of the assignment needs a scheduler that re-queries `RandomTargetBitrate` every 25 ms and
adapts the proportional split to the new targets. The Step 2 groundwork (`DispatchingScheduler`,
`ProportionalSelector`) already does the splitting. What's missing is a periodic refresh and a
rule for what happens to the byte counters when the targets change.

Decisions made this session (to be recorded in NOTES.md):
- **D13 refresh mechanism: the dispatcher thread itself.** It sleeps with `cv.wait_until(next_refresh)`
  and calls a selector refresh hook on its own thread. Rejected:
  - Poller thread with an atomic `shared_ptr` swap. C++17 has no `std::atomic<shared_ptr>`;
    libstdc++'s `atomic_load` takes a hidden spinlock on every packet; it adds a second thread
    lifecycle; it's harder to test deterministically.
  - Lazy check of the clock on every packet. It doesn't literally poll every 25 ms when there's
    no traffic.
- **D14 counters: reset only when the targets actually change.** That means building a new
  `ProportionalSelector`. If the targets are identical, the counters are kept, so it behaves
  exactly like Step 2. Cost: each window's rounding error (≤ (N-1)·L_max) is forgotten, not
  repaid. Rejected: resetting every tick (worse than Step 2 when targets are constant) and
  carrying the deficit over (a new algorithm and a new proof).
- **D15 B1: report only.** Unit tests use the mock helper with changing targets. Main uses the
  provided `RandomTargetBitrate` as it is. SOLUTION.md explains that the binary never sees a
  change.

Defaults I'll apply unless you object (also recorded in NOTES):
- Refresh failures keep the old targets: the helper throws, returns an empty or all-zero vector,
  or returns a vector of a different size (the tunnel count is constant, per `ITunnelSelector`).
  The selector throws; the dispatcher catches, logs at ERROR, counts it in a new
  `DispatchStats::m_refresh_failures`, and continues.
- The refresh runs *before* the batch that was just swapped out is sent, so that batch uses the
  fresh targets. Missed ticks are skipped (`next = now + period`), never replayed.
- The first query happens in the constructor (as in Step 2); the first refresh happens
  25 ms after `Start()`.
- Main hard-codes `DynamicTargetBitrateScheduler` with `RandomTargetBitrate` (same pattern as D9/D11).

## Git
`git checkout -b step3-dynamic-target-bitrate` from `step2-const-target-bitrate`. Open question 7
is resolved as **D16: stacked branches**. Each step branches from the one before, and the whole
stack is merged into master at the end, so every step's history is kept. Recorded in NOTES.md in
item 1. One commit per item below; the pre-commit hook must pass,
never `--no-verify`.

## Changes

1. **Plan + decisions**: `plans/step3_dynamic_target_bitrate.md` (copy of this plan) and D13–D16
   plus the defaults in `NOTES.md`. Open questions 4, 5 and 7 are marked resolved.

2. **Refresh hook in the base**
   - [include/scheduler/abstract/i_tunnel_selector.h](include/scheduler/abstract/i_tunnel_selector.h):
     add two non-pure virtuals, both called only on the dispatcher thread:
     - `virtual std::chrono::steady_clock::duration RefreshPeriod() const { return zero; }`
       (zero means never);
     - `virtual void Refresh() {}`.
     RR and Proportional are unchanged.
   - [src/scheduler/dispatching_scheduler.cpp](src/scheduler/dispatching_scheduler.cpp) `dispatch_loop`:
     - if the period is > 0, use `m_cv.wait_until(lock, next_refresh, pred)`, otherwise keep the
       current `wait`;
     - after unlocking, if `now >= next_refresh`, call `try_refresh()` (catch, log at ERROR,
       `++m_refresh_failures`), then send the batch;
     - the exit condition (stopping and the queue empty) is unchanged.
   - [include/scheduler/dispatching_scheduler.h](include/scheduler/dispatching_scheduler.h): add
     `m_refresh_failures` (written only by the dispatcher) to the members, the stats and the
     summary log; update the class comment.
   - Tests in `dispatching_scheduler_tests.cpp`:
     - a fake selector with a 1 ms period gets `Refresh()` on the dispatcher thread, also with no
       traffic (wait for ≥ 3 calls with a generous timeout, with no assertion on exact timing);
     - zero period means `Refresh()` is never called;
     - a throwing `Refresh()` is counted, and dispatching continues.

3. **`DynamicTargetSelector`**: new `include/scheduler/dynamic_target_selector.h` and
   `src/scheduler/dynamic_target_selector.cpp`, added to `CORE_SRC_FILES`.
   - Constructor `(shared_ptr<ITargetBitrateHelper>, duration period = 25ms)`: throws on a null
     helper or period ≤ 0, queries the helper once and builds a `ProportionalSelector`. It owns
     the helper, which complies with the R1 subclassing rule.
   - `SelectTunnel` and `TunnelCount` delegate to the inner selector. `RefreshPeriod()` returns
     the period.
   - `Refresh()`:
     - query the helper;
     - if the result equals `m_targets`, return;
     - if the size differs, throw `std::runtime_error`;
     - otherwise build a new `ProportionalSelector(new)` (its constructor validates, so a failure
       leaves the old one in place), then move-assign it and update `m_targets`;
     - log the new targets at DEBUG.
   - Tests in `dynamic_target_selector_tests.cpp` call `Refresh()` directly, so nothing depends
     on timing:
     - the initial split matches `ProportionalSelector`;
     - identical targets keep the counters (the exact sequence equals a plain
       `ProportionalSelector` run);
     - changed targets reset the counters, and the post-change split meets the bound from
       `proportional_bound.h`;
     - empty, all-zero, wrong-size and throwing helpers keep the old targets;
     - a null helper or a bad period throws.

4. **`DynamicTargetBitrateScheduler`**: new `include/scheduler/dynamic_target_bitrate_scheduler.h`
   and `.cpp`. It's `final` and forwards `(tunnel_manager, helper, period = 25ms)` to
   `DispatchingScheduler` with a `DynamicTargetSelector`, mirroring
   [const_target_bitrate_scheduler.cpp](src/scheduler/const_target_bitrate_scheduler.cpp).
   Tests in `dynamic_target_bitrate_scheduler_tests.cpp`, using the existing
   `MockTunnelManager` / `RecordingTunnelManager` and `MockTargetBitrateHelper`:
   - the helper is re-queried while running, and every call after construction happens on the
     dispatcher thread;
   - with 8 concurrent producers, every packet is delivered exactly once, `SendPacket` runs on a
     single thread, and `Stop` drains the queue;
   - a target change mid-run moves the split (the mock switches targets after N calls; the check
     looks at bytes after the switch, using loose ratios).

5. **Main wiring**: in [src/main.cpp](src/main.cpp), replace `ConstTargetBitrateScheduler`/
   `ConstTargetBitrate` with `DynamicTargetBitrateScheduler`/`RandomTargetBitrate`.

6. **Results + docs**: Step 3 results and caveats in NOTES.md, and a Step 3 section in
   SOLUTION.md covering:
   - D13–D15;
   - the per-window error bound and the fact that it isn't repaid;
   - B1;
   - 40 wake-ups/s when idle.

## Reused
- `ProportionalSelector` ([proportional_selector.h](include/scheduler/proportional_selector.h)):
  unchanged.
- `make_selector` pattern from `const_target_bitrate_scheduler.cpp`.
- `tests/components/scheduler/proportional_bound.h`, `tests/mocks/mock_target_bitrate_helper.h`,
  `tests/mocks/recording_tunnel_manager.h`.

## Verification
- `cmake --build build -j4 && ctest --test-dir build --output-on-failure`. All existing
  68 tests and the new ones must pass.
- Repeat the new suites: `./build/tests/unit-tests --gtest_filter='Dynamic*:DispatchingScheduler*' --gtest_repeat=50 --gtest_shuffle`.
- TSan build (command in the NOTES validation checklist): the scheduler tests ×20 shuffled, plus
  a 20 s binary run, with 0 reports.
- `./build/src/interview-scheduler` for 20 s. Check:
  - enqueued == sent, with 0 failures and `refresh_failures=0`;
  - the per-tunnel byte ratios match the fixed random targets (because of B1);
  - CPU is roughly what Step 2 used.
- Before the docs commit, run a `cpp-reviewer` and `qa-auditor` pass, as at the end of earlier
  stages.
