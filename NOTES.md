# NOTES

Working notes for the scheduler assignment. Read at the start of every session.
Each decision records the options considered and why the others were rejected.

## Decisions

Step 1 decisions, 2026-12-11. Option labels refer to `plans/step1_round_robin.md`.

### D-send: path from Enqueue to SendPacket
- Options: A) atomic RR counter in `Enqueue` that calls `SendPacket` directly.
  B) atomic counter plus a mutex around `SendPacket` on producer threads.
  C) dispatcher thread fed by a queue.
- Chosen: C. The queue is an unbounded `mutex` + `condition_variable` +
  `deque<shared_ptr<Packet>>`. The dispatcher swaps the whole deque out under the lock and sends
  the batch with the lock released (D4 A′).
- Why: the spec requires single-threaded tunnel manager access and "a dispatcher loop".
  Steps 2/3 need a home for per-tunnel byte state and the 25 ms refresh. This also resolves
  open question 3: the dedicated-thread reading.
- Rejected: A breaks the single-thread rule. With B, calls still come from many threads, a slow
  send stalls the generators, and Step 3 has nowhere to refresh targets.

### D1: code structure, composition
- Chosen: `DispatchingScheduler` owns the queue and thread and holds an `ITunnelSelector`
  strategy. `RoundRobinScheduler` installs a `RoundRobinSelector`.
- Rejected: a base class with a virtual hook (couples the steps), and three standalone classes
  (the concurrency code copied three times).

### D2: lifecycle, explicit Start/Stop on the concrete class
- `IScheduler` stays unchanged, per the user. `Stop()` is idempotent and drains, then joins. The
  destructor calls `Stop()`. Shutdown order in main: generators stop, then `scheduler->Stop()`.
- Rejected: starting the thread in the constructor (the object can't exist without a running
  thread), and adding Start/Stop to `IScheduler` (an interface change).

### D6a: Enqueue after Stop
- Chosen: log at ERROR, count it as `rejected`, document it as a precondition violation. It
  can't happen in main because the generators stop first. Rejected: assert/terminate.

### Defaults accepted with the Step 1 plan
- D3: the tunnel is chosen on the dispatcher thread, so the selector state is plain (no atomics).
- D5: `cv.wait` with a predicate, `notify_one` on every Enqueue. Step 3 will add `wait_until`.
- D6b: if `SendPacket` throws, catch it, log at ERROR, count it in `send_failures`, continue.
- D7: tunnel ids are dense indexes 0..N-1 (spec: "IDs 0..3", and the helper vector is indexed by
  position). The selector takes a count, default 4, which must be > 0.
- D8: `DispatchStats` (enqueued, rejected, sent, send_failures, per-tunnel packets/bytes) is
  read after `Stop()` only, so the join gives the needed ordering.
- D9: main hard-codes RR for now.
- Git: branch `step1-round-robin`, one commit per plan item.

### Build: strict warnings on our code only
- `cmake/strict_warnings.cmake` adds `-Werror -Wshadow -Wnon-virtual-dtor -Wold-style-cast` and
  more to our sources and tests only, per source file. Provided code keeps the root
  `-Wall -Wextra -Wpedantic`. The conversion flags are skipped for now.
- The user allowed a small edit to `tests/CMakeLists.txt` and a new file in
  `include/scheduler/abstract/` (`i_scheduler.h` itself stays protected).

Step 2 decisions, 2026-12-12. Plan: `plans/step2_const_target_bitrate.md`.

### D10: proportional metric, lowest sent/target ratio with look-ahead
- Options: A) lowest `(bytes_sent_i + size) / target_i`. B) max absolute headroom
  `target_i * t - sent_i`. C) smooth weighted round robin over packet counts.
- Chosen: A. It is the user's "push to the most available tunnel" idea, with load normalized
  by target.
- Why: it gives a 1:2:4:8 split at any input rate. Proven bound for every prefix of the stream,
  with W = sum of targets and L = max packet size: tunnel i's overshoot is at most
  (N-1)·L·w_i/W (1.6·L for tunnel 3) and its undershoot at most (N-1)·L·(W-w_i)/W. Proof: the
  chosen tunnel's (s_i+L)/w_i is at most the weighted mean (S+N·L)/W. Worst overshoot measured by
  the reviewer: about 1.55·L (bimodal 32/1400 sizes).
- Rejected: B water-fills when input (about 12 Mbps, measured) is below the targets (30 Mbps):
  tunnels 0 and 1 get nothing, and 2 and 3 split 2:10. Above target, B spreads the surplus
  evenly instead of in proportion, and it needs a clock. C counts packets, not bytes, and
  sizes vary from 32 to 1400 B.
- Defaults that came with it:
  - Exact integer comparison `(s_i+L)*t_j < (s_j+L)*t_i`. Units cancel. Overflow only past
    about 1e15 bytes per tunnel.
  - Ties go to the lowest index.
  - A zero-target tunnel is never chosen. An empty or all-zero target vector throws.
  - The helper is queried once, in the constructor. The targets live in the selector (R1).
  - Byte counters are cumulative. Step 3 needs a reset or decay when the targets change.

### D12: overflow and send-failure accounting, document only (2026-12-12)
- Overflow of `(bytes+size)*target`: document the assumption (targets up to about 1e6 kbps) and
  add no guard. Rejected: throwing on large targets.
- The selector charges bytes before `SendPacket`, so a failed send leaves them counted. Keep
  `ITunnelSelector` unchanged and document it. Rejected: an `OnSendFailed` callback.
- Both came from the Step 2 review; the provided code can trigger neither.

### D11: main wiring
- Chosen: main hard-codes `ConstTargetBitrateScheduler` with `ConstTargetBitrate`, as D9 did
  for RR. Rejected: a CLI argument (more code in main), and a config key (configs are
  protected).

Step 3 decisions, 2026-12-12. Plan: `plans/step3_dynamic_target_bitrate.md`.

### D13: who refreshes the targets every 25 ms, the dispatcher thread
- Options: A) poller thread publishing a fresh `ProportionalSelector` through an atomic
  `shared_ptr` (the user's first idea). B) dispatcher sleeps with `cv.wait_until(next_refresh)`
  and calls `ITunnelSelector::Refresh()` on its own thread. C) lazy clock check per packet
  inside `SelectTunnel`.
- Chosen: B. All scheduling state stays on one thread: no atomics, no second thread lifecycle,
  and it really polls every 25 ms. D5 had planned this.
- Rejected: A. C++17 has no `std::atomic<shared_ptr>`; the free `atomic_load` on a `shared_ptr`
  takes a lock from libstdc++'s global mutex pool (`_Sp_locker`) on every packet (first written
  as "spinlock", corrected 2026-12-13); it adds a second thread to start, stop and join (inside
  the selector because of R1), and is harder to test deterministically. Its one
  advantage, a slow helper not delaying sends, doesn't apply: the provided helper takes
  microseconds. C: no queries without traffic, so not literally "every 25 ms".
- Costs accepted: an optional hook in `ITunnelSelector` (defaults to no-op), and about 40
  dispatcher wake-ups per second even when idle.

### D14: counters on a target change, carry each tunnel's byte deviation (revised 2026-12-12)
- First choice was A) reset only when the targets change. Both Step 3 reviewers (cpp-reviewer and
  qa-auditor) showed it is biased: after a reset the look-ahead sends the first packets to the
  largest tunnel, so with targets that drift a little every tick the smallest tunnel lost
  22% (37 pkt/window) to 100% (5 pkt/window) of its share (measured with the real selector,
  `TargetsChangingEveryRefresh_LongRunShareFollowsTargets` with the old code).
- Options then: rescale the counters `s_i·w_i'/w_i` (keeps normalized load); carry the byte
  deviation; reset only on big changes; keep A and document.
- The user chose rescaling first. Measured: drift fixed (≤ 0.14%), but with random redraws the
  error random-walks (0.96% at 5 pkt/window over 100 s, growing with √changes), because each
  change multiplies a tunnel's byte deviation by `w'/w`.
- Chosen (user, after the measurements): carry the byte deviation,
  `s_i' = w_i'·S/W' + (s_i − w_i·S/W)` in `ProportionalSelector::SetTargets`. The cumulative
  error is the current deviation, bounded at about (N-1)·L_max whatever the number of changes.
  Measured worst over 100 s of per-tick changes: about 0.05% (all four scenarios).
- Full comparison, the four scenarios of `TargetsChangingEveryRefresh_LongRunShareFollowsTargets`
  (seed 7), worst tunnel's long-run error. Carry is the committed code; reset and rescale were
  reproduced by the SOLUTION.md audit (2026-12-13) with scratch reimplementations:

  | Rule | drift 37 | drift 5 | random 37 | random 5 |
  |---|---|---|---|---|
  | reset | -22.4% | -100% | 0.13% | 0.88% |
  | rescale | 0.021% | 0.139% | 0.130% | 0.956% |
  | carry | 0.0067% | 0.0498% | 0.0008% | 0.0275% |
- Costs accepted: signed int64 arithmetic; a tunnel that is behind is repaid with a short burst
  (bounded by its deviation); a negative result is clamped to 0 (debt forgiven); up to 1 byte of
  rounding per tunnel per change; counters become virtual, not bytes sent. Identical targets
  skip `SetTargets`, so constant targets behave exactly like Step 2.
- Overflow: `w_i·S` needs S < 2^64 / max target, the same order as D12.

### D15: bug B1, fixed with the user's explicit OK (revised 2026-12-13)
- First choice: report only, test adaptation with scripted helpers. Rejected then: fixing the
  helper (provided code) and writing our own helper (main would not use
  `random_target_bitrate.cpp`).
- Revised: the user asked to fix it and lifted the `target_bitrate_helper` deny rules.
  `RandomTargetBitrate` now keeps a `mutable std::mt19937_64` seeded once. The default
  constructor seeds from `std::random_device` (not a timestamp: two instances created close
  together would collide); an explicit-seed constructor replays a run; main logs `Seed()`.
  Re-seeding with "now" on every call was rejected (wasteful, and two calls in the same clock
  tick would repeat).
- Thread safety: the call advances state, so calls must not overlap. Ours are ordered: the
  constructor's thread, then only the dispatcher (the thread start orders them). Documented in
  the header.

### D16: git workflow, stacked branches
- Each step branches from the previous step's branch; the whole stack is merged into master at
  the end, keeping every step's history. Step 3: `step3-dynamic-target-bitrate` from
  `step2-const-target-bitrate`.

### Defaults accepted with the Step 3 plan
- A failed refresh keeps the old targets: the helper throws, or returns an empty, all-zero or
  different-size vector. `Refresh()` throws; the dispatcher logs at ERROR, counts it in
  `DispatchStats::m_refresh_failures`, and continues.
- The refresh runs before the swapped-out batch is sent, so that batch uses the fresh targets.
  Missed ticks are skipped (`next = now + period`), never replayed.
- The helper is first queried in the constructor; the first refresh is one period after
  `Start()`.
- Main hard-codes `DynamicTargetBitrateScheduler` with `RandomTargetBitrate` (as D9/D11).

<!--
Template:
### D1: <title> (YYYY-MM-DD)
- Options: A) ... B) ...
- Chosen: ...
- Why: ...
- Rejected because: ...
-->

## Open questions (need a decision)

1–3. Resolved in Step 1 (D-send, D2).
4. Resolved by D10 (Step 2) and D14 (Step 3).
5. Resolved by D15: fixed with the user's OK (2026-12-13).
6. **What's in the submission ZIP** (CLAUDE.md, NOTES.md, .claude/?).
7. Resolved by D16: stacked branches, merged into master at the end.
8. Resolved by D10: aim for ratios.

Step 1 decision list with options: `plans/step1_round_robin.md`.

## Scope of editable code

- Allowed: `include/scheduler/` (new files), `src/scheduler/`, `src/main.cpp` (TODO),
  `src/CMakeLists.txt` (CORE_SRC_FILES), new tests under `tests/components/scheduler/`,
  new mocks under `tests/mocks/`, `SOLUTION.md`, `README.md`, `NOTES.md`.
- Protected (deny rules in `.claude/settings.json`): all other provided code, existing tests
  and mocks, configs, scripts, hooks, docs, root CMakeLists. Changing them needs explicit OK.
- `include/target_bitrate_helper/` and `src/target_bitrate_helper/`: the user lifted the deny
  rules on 2026-12-13 to fix B1. Only `RandomTargetBitrate` was changed.
- `include/scheduler/abstract/i_scheduler.h` stays unchanged (the user's decision). New files
  in `include/scheduler/abstract/` are allowed.
- `tests/CMakeLists.txt`: only the strict-warnings hook is allowed.

## Integration facts

- Input: `IScheduler::Enqueue(shared_ptr<Packet>)`, called concurrently from one thread per
  generator (`PacketGenerator::generate_loop`).
- Output: `ITunnelManager::SendPacket(tunnel_id, packet)`, returns void. No feedback, no state,
  no load or capacity query. The scheduler must track bytes sent per tunnel itself.
- Targets: `ITargetBitrateHelper::GetTargetBitrateKbps()` returns `vector<uint64_t>` (kbps),
  one entry per tunnel. Its size is the only source for the tunnel count (4).
- Wiring: main → `PacketGeneratorManager(config, scheduler)` → `GeneratorFactory` → each
  `PacketGenerator` holds a `shared_ptr<IScheduler>`.

## Known issues in provided code (reported, not fixed)

- **B1 (fixed 2026-12-13, user's OK, D15)** `RandomTargetBitrate::GetTargetBitrateKbps`
  recreated `mt19937(42)` per call → returned the same vector every time, so Step 3's 25 ms
  re-query never saw a change. Now seeded once; `RandomTargetBitrateTest` covers it.
- **B2** `RandomPacketGenerationLogic::GetNextPacketDelay` truncates to whole ms. At rate 1200,
  1000/1200 = 0.83 → 0 ms, so generator 0 mostly spins with `sleep_for(0)`. Real input rate is
  likely far above the spec's 1500 pkt/s. Not yet measured.
- **B3** `PacketGeneratorManagerTests` YAML nests generators under `packet_generator: types:`
  (a map), so `Size()` returns 0 and the tests exercise 0 generators. Start/Stop tests are empty.
- **B4** Packet IDs are per-generator counters, not globally unique (spec says unique).
  Loss/duplication checks need `(generator, id)` or pointer identity.
- **B5** Docs vs code: helper returns `vector<uint64_t>` not `vector<int>`; configured sizes
  32–1400 B vs spec 100–1200 B.
- **B6** Unknown generator `type` leaves `logic == nullptr` → null deref in `generate_loop`.
  `PacketGenerator::Stop` clears `m_thread_running` before join.
- **B7** Generator shutdown can take up to 10 s. `GetNextPacketDelay` clamps the rate to at
  least 0.1 pkt/s, so a low draw sleeps up to 1000/0.1 ms, and `Stop()` waits for that sleep.
  With rate N(1200, 300), a draw near 0 is about a 4σ event, so a few happen per ~40k packets.
  QA measured a 4.5 s `packet_manager->Stop()`.
- **B8** `docs/build_and_run_linux.md` gives the binary as `./build/interview-scheduler`; it is
  built at `./build/src/interview-scheduler`. docs/ is protected, so not fixed. CLAUDE.md is
  fixed.
- **B9 (flaky test)** `RandomPacketGenerationLogicTests.ConsistentRNGSeeding` asserts that one
  packet size drawn from each of two independently seeded generators differs. Integer sizes from
  a narrow distribution collide sometimes: 6 failures in 2000 repeats (about 0.3%, measured
  2026-12-13). It blocked one pre-commit run; a retry passed. Provided test, not changed.

## Validation checklist (per scheduler)

- Deterministic unit tests with mock `ITunnelManager` / `ITargetBitrateHelper`, no
  timing-based assertions.
- Every enqueued packet sent exactly once (no loss, no duplication) under concurrent producers.
- `SendPacket` always invoked from the same thread id.
- Run tests under ThreadSanitizer:
  `cmake -S . -B build-tsan -DCMAKE_CXX_FLAGS="-fsanitize=thread -g -O1" && cmake --build build-tsan -j && setarch $(uname -m) -R ./build-tsan/tests/unit-tests`
  (`setarch -R` disables ASLR; without it TSan aborts with "unexpected memory mapping" on this
  WSL2 6.18 kernel.)
- In SOLUTION.md label every number as measured or estimated.

## Step 1 results (2026-12-11)

Commits on `step1-round-robin`, oldest first:
- `9073f84` decisions;
- `183e0ef` / `0d157a1` strict warnings;
- `f2b781b` dispatcher;
- `8628c99` RR;
- `a0d419e` main wiring;
- `0ca8a6c` results;
- `ab199fc` agent and config files (user);
- `3fc197f` constant renames (user);
- `5a66509` QA follow-up tests;
- `53ff163` `final` and the subclassing rule.

- Unit tests (measured): 15 `DispatchingSchedulerTest` + 7 `RoundRobin*` tests, 54 in total,
  all passing, including 50 shuffled repeats of the scheduler tests. They cover:
  - FIFO order and the exact RR sequence;
  - exactly-once delivery, checked by pointer, under 8 concurrent producers;
  - SendPacket always on one thread that is not a producer;
  - lifecycle edge cases and send failures.

  Added after the QA audit, using the gated `RecordingTunnelManager`:
  - Stop with packets guaranteed to be queued;
  - producers not blocked by a slow send;
  - Stop racing producers;
  - delivery while running.
- TSan (measured): scheduler tests ×20 shuffled repeats, plus a full 20 s `interview-scheduler`
  run. 0 reports.
- `./build/src/interview-scheduler` with `configs/default.yaml`, 20 s (measured, one run):
  - enqueued=53698, sent=53698, send_failures=0, rejected=0, undelivered=0.
  - Per tunnel: 13425 / 13425 / 13424 / 13424 packets, about 7.55 MB each.
  - Input is about 2685 pkt/s and about 12 Mbps, well above the spec's 1500 pkt/s (consistent
    with B2).
  - CPU for the whole process: 0.45 s user + 1.09 s sys over 20 s wall, about 7% of one core.
    That includes the generators and debug logging; the scheduler alone was not isolated.

## Step 2 results (2026-12-12)

Commits on `step2-const-target-bitrate`, oldest first:
- `bbd5c16` plan and decisions;
- `84a0e22` `ProportionalSelector`;
- `7fadc96` `ConstTargetBitrateScheduler` + mock helper;
- `c746613` main wiring;
- `36c6eaf` test hardening after review (adversarial sizes, undershoot bound).

- Unit tests (measured): 9 `ProportionalSelectorTest` + 5 `ConstTargetBitrateSchedulerTest`,
  68 in total, all passing; 50 shuffled repeats of the Step 2 tests pass. The bound (over and
  under) is checked after every packet, for a smooth size permutation and for 5 adversarial
  orders. Mutations (target-blind selector, no look-ahead) make the tests fail.
- TSan (measured): scheduler + selector tests ×20 shuffled, plus a full 20 s binary run
  (enqueued=sent=53118). 0 reports.
- `./build/src/interview-scheduler`, default build (empty `CMAKE_BUILD_TYPE`), debug logging,
  20 s (measured, one run):
  - enqueued=88145, sent=88145, send_failures=0, rejected=0, undelivered=0 (about 4400 pkt/s;
    input rate varies a lot between runs and builds because of B2: QA measured 1870 pkt/s
    with trace logging, Step 1 measured 2685).
  - Bytes per tunnel: 3391660 / 6783367 / 13567395 / 27135219 = 1 : 2.0000 : 4.0003 : 8.0006.
    Tunnel 3 was 477 B over ideal (bound 2240 B).
  - Packets per tunnel: 7444 / 13156 / 23522 / 44023 (see caveat on packet sizes).
  - CPU for the whole process: 0.77 s user + 1.38 s sys over 21.2 s wall, about 10% of one
    core, generators and logging included. Enqueue-to-send latency was not measured.

## Step 2 caveats (for SOLUTION.md)

- **Ratios, not absolute bitrates.** Input (about 8–20 Mbps measured) is below the 30 Mbps
  target sum, so each tunnel gets its share but only about 27–68% of its absolute kbps target.
  Above 30 Mbps it would overshoot in proportion. Meeting absolute targets would need holding
  packets, which the spec forbids.
- **Packet sizes are biased per tunnel.** Packet counts are not 1:2:4:8; average size rises from
  about 455 B (tunnel 0) to 616 B (tunnel 3). The look-ahead term penalizes a large packet more
  on a low-target tunnel. Bytes, which is what bitrate measures, stay proportional.
- **Look-ahead tradeoff.** Plain `s_i/w_i` has a tighter overshoot bound for the largest tunnel
  (L·(W-w_i)/W); look-ahead is tighter for the small tunnels and keeps a large early packet off
  them. Chosen: look-ahead (minimizes the largest normalized load after each assignment).
- **Selector bytes are charged before `SendPacket`.** If a send throws (D6b), the selector counts
  bytes that `DispatchStats` doesn't. Cannot happen with the provided `TunnelManager`.
- **Overflow** of the cross-product needs about 2^64 / max_target bytes on one tunnel: about
  1.15e15 bytes at 16000 kbps, much sooner if a helper returned huge values. No guard.

## Step 3 results (2026-12-12)

Commits on `step3-dynamic-target-bitrate`, oldest first:
- `14ec067` plan and decisions;
- `a297985` refresh hook in `ITunnelSelector` / dispatcher;
- `c88d1eb` `DynamicTargetSelector`;
- `ba64940` `DynamicTargetBitrateScheduler`;
- `c1127cd` main wiring;
- `2656922` D14 revised (byte-deviation carry), after the reviews;
- `dc5c963` review follow-ups (guard tests, period cap, comments).

- Unit tests (measured): 90 in total, all passing. Scheduler suites: 19 `DispatchingScheduler`,
  14 `ProportionalSelector`, 8 `DynamicTargetSelector`, 5 `DynamicTargetBitrateScheduler`.
  20 shuffled repeats of the Step 3 suites pass. Mutations that the tests catch:
  - reset on change (fails the long-run drift test, 22–100% short on tunnel 0);
  - reset on every refresh (fails `UnchangedTargets_CountersKept_SameChoicesAsStep2`);
  - refresh on every batch (fails `LongRefreshPeriod_NotRefreshedPerBatch`).
- Long-run share with targets changing every refresh (measured, 100 s of 25 ms windows, real
  selector): worst tunnel error about 0.05% for drift and random redraws, at 5 and 37 packets per
  window. The test asserts < 0.2%.
- TSan (measured): scheduler suites ×20 shuffled, plus a full binary run (54277 sent). 0 reports.
- `./build/src/interview-scheduler`, default build, debug logging, 20 s (measured, one run):
  - enqueued=77932, sent=77932, send_failures=0, rejected=0, undelivered=0,
    refresh_failures=0.
  - Targets are fixed at 4371 / 8169 / 9557 / 2651 kbps because of B1.
  - Bytes per tunnel 7804952 / 14587274 / 17065874 / 4733866. The errors against the ideal
    share, -248 / +68 / +147 / +33 B, are inside the bound 742 / 1386 / 1622 / 450 B.
  - CPU: 0.80 s user + 1.24 s sys over 25.0 s wall for the whole process. The wall time includes
    the generators' slow shutdown (B7).
- Idle (QA measured): about 40 wake-ups/s, 0.2% of one core with no producers.

After the B1 fix (`42f8c89`, 2026-12-13), measured, one run each:
- Unit tests: 93, all passing (3 new `RandomTargetBitrateTest`).
- End-to-end harness (scratch program, not in the repo):
  - It runs main's pipeline (real generators, real `RandomTargetBitrate`) with wrappers that
    record each target change and send in order, all on the dispatcher thread.
  - 10 s: 621 helper calls and 621 changes; 34666 enqueued, 34666 sent; refresh_failures=0.
  - Bytes per tunnel against the time-weighted ideal: +234 / +76 / +57 / -366 B out of about
    4.8 MB each, at most 0.008%.
- `./build/src/interview-scheduler`, 20 s, debug logging:
  - 33655 enqueued, 33655 sent, refresh_failures=0.
  - Bytes per tunnel about equal (4.55 / 4.45 / 4.48 / 4.44 MB), as expected: targets redrawn
    uniformly every 25 ms average out over a run.
  - CPU: 0.38 s user + 0.89 s sys over 24.7 s wall.
- TSan binary run: 87018 sent, 0 reports.

## Latency (2026-12-13)

Tool: `tools/latency_bench.cpp` → `./build/src/latency-bench [seconds]`, run from the repo root
(commit `0f379db`).
- It runs main's pipeline: real generators, `RandomTargetBitrate`, the Step 3 scheduler and
  `TunnelManager`.
- An `IScheduler` decorator stamps each packet just before `Enqueue`, so the measurement includes
  the producer's wait on the queue lock. A tunnel manager wrapper stamps it on entry to
  `SendPacket`.
- Bias: the recorder's mutex adds a hash-map insert or erase (roughly 100 ns) to each Enqueue and
  each send.

Measured, 20 s requested, debug logging, one run each. The rate is an average over first enqueue
to last send (about 28 s, which includes the generators' slow shutdown, B7):

| Build | Packets | Avg rate | mean | p50 | p90 | p99 | p99.9 | max (µs) |
|---|---|---|---|---|---|---|---|---|
| default (no `-O`) | 55673 | 1988 pkt/s | 30.1 | 33.8 | 41.0 | 68.3 | 140.7 | 309.6 |
| Release (`-O3`) | 61517 | 2117 pkt/s | 27.3 | 30.8 | 37.9 | 59.9 | 122.6 | 393.7 |

- An earlier default-build run: 89349 packets, p50 23.4, p99 69.8, max 271.8 µs. The rate in
  that output was overstated (divided by the requested 20 s); fixed before the commit.
- All runs: unmatched=0, enqueued == sent, refresh_failures=0. TSan run of the bench (10 s,
  44198 packets): 0 reports.
- Reading: the build type barely matters, so latency is dominated by waking the dispatcher (a
  futex wake plus a context switch on WSL2), not by the selector or the queue. The tail (p99.9,
  max) is consistent with scheduling jitter and with a packet waiting behind a batch or a refresh.
  We didn't break it down further. Everything stays well under 1 ms.
- Not measured: latency at exactly 1500 pkt/s (the input rate isn't controllable, B2), and on
  native Linux instead of WSL2.

## Step 3 caveats (for SOLUTION.md)

- **B1 is fixed (D15 revised).** Before the fix, the binary never saw a target change. The
  results above under "Targets are fixed" are from before the fix.
- **The binary's own summary can't show adaptation.** Its per-tunnel totals average over
  hundreds of target changes. The end-to-end check against the time-weighted ideal lives in a
  scratch harness, not in the repo.
- **Refresh runs at batch boundaries.** If a batch is long (backlog or slow sends), the refresh
  waits until the batch is sent, and the whole batch uses the older targets. Missed ticks are
  skipped.
- **Timing claims without a test:** the 25 ms cadence under load, the skipping of missed ticks,
  and the first refresh one period after `Start()`. Testing these needs an injectable clock;
  the only evidence is the idle measurement.
- **Repayment bursts.** After a change, a tunnel that was behind gets the next few packets until
  it catches up (at most about (N-1)·L_max bytes).
- **Targets are not range-checked** (1000–10000 per the spec). Partially zero vectors are
  accepted; all-zero, empty or wrong-size ones are refresh failures.

## Non-delivery cases (for SOLUTION.md)

The spec says never drop. These are the only paths where a packet is not sent, and each one is
logged at ERROR and counted in `DispatchStats`:
- **Selector returns an invalid tunnel id** (`m_send_failures`). This is a selector bug and
  can't happen with RR. The user chose drop + log over a fallback tunnel (2026-12-12).
- **`SendPacket` throws** (`m_send_failures`). D6b.
- **`Enqueue` after `Stop()`** (`m_rejected`). A precondition violation, D6a. It can't happen in
  main, because the generators stop first.
- Not a non-delivery, but related: when `SendPacket` throws, `ProportionalSelector` has already
  counted the bytes for that tunnel (D12), so its split drifts slightly from `DispatchStats`.
- **`Stop()` without `Start()`** (`m_undelivered`). Sending on the caller's thread would break
  the single-thread rule.

## Known risks and limits (Step 1)

- **R1 destructor order.** `~DispatchingScheduler` joins the dispatcher after the subclass's
  members are destroyed. The rule, decided 2026-12-12: per-policy state lives in the
  `ITunnelSelector`, and concrete schedulers are `final` and only forward constructor
  arguments. This is documented in `dispatching_scheduler.h`.
- **R2 unenforced preconditions.** Calling `Stop()` from two threads at once, or `GetStats()`
  while running, is a data race. Both are documented in the header; neither happens in main.
- **Unbounded queue.** Memory grows if the dispatcher falls behind; that's the price of
  never dropping.

## Other notes

- Strict warning flags apply to the scheduler sources only, not the tests. The user decided
  this on 2026-12-12; tests keep the root `-Wall -Wextra -Wpedantic`.
- The provided `.clang-tidy` has `AnalyzeTemporaryDtors`, which clang-tidy 18 rejects. It prints
  an error on every lint but doesn't fail it. Reported, not changed.
- The pre-commit build uses `-j$(nproc)`, which has been killed with exit 137 (most likely out
  of memory) on this WSL machine. If a commit fails silently, retry it, or build with `-j4`
  first.
