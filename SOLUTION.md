# SOLUTION

All three scheduler steps are implemented: `RoundRobinScheduler`, `ConstTargetBitrateScheduler`
and `DynamicTargetBitrateScheduler`. `main` runs the Step 3 scheduler with `RandomTargetBitrate`.
With the project owner's OK we also fixed a bug in the provided `RandomTargetBitrate` (B1,
section 6), which otherwise returned the same targets on every call.

```bash
cmake -S . -B build && cmake --build build -j4
ctest --test-dir build --output-on-failure      # 93 unit tests
./build/src/interview-scheduler                 # from the repo root (loads configs/default.yaml)
./build/src/latency-bench 20                    # enqueue-to-send latency, 20 s
```

Numbers below are labelled as measured (with build and conditions) or estimated. All measurements
were taken on one machine under WSL2 (kernel 6.18), one run each unless stated otherwise.

## 1. Architecture and data flow

```
 PacketGenerator threads (one per config entry)
   │  Enqueue(shared_ptr<Packet>)            ← many threads
   ▼
 DispatchingScheduler
   │  mutex + condition_variable + std::deque  (unbounded FIFO)
   ▼
 dispatcher thread (exactly one)
   │  take_batch(): swap the whole deque out under the lock
   │  refresh_if_due(): every RefreshPeriod (25 ms in Step 3) → ITunnelSelector::Refresh()
   │                     └─ DynamicTargetSelector → ITargetBitrateHelper::GetTargetBitrateKbps()
   │  send_one() per packet, lock released:
   │     tunnel = ITunnelSelector::SelectTunnel(packet)
   │     ITunnelManager::SendPacket(tunnel, packet)    ← only ever called here
   ▼
 TunnelManager (provided; a trace-log sink)
```

The design is one engine plus a strategy. `DispatchingScheduler`
([dispatching_scheduler.h](include/scheduler/dispatching_scheduler.h)) owns everything
concurrent: the queue, the dispatcher thread, `Start`/`Stop`, draining, statistics
(`DispatchStats`) and the periodic refresh. The policy is an `ITunnelSelector`
([i_tunnel_selector.h](include/scheduler/abstract/i_tunnel_selector.h)) that picks a tunnel per
packet and is only ever called on the dispatcher thread. The three schedulers the spec asks for
are thin `final` classes that only build the right selector:

| Scheduler | Selector | Targets |
|---|---|---|
| `RoundRobinScheduler` | `RoundRobinSelector` | none |
| `ConstTargetBitrateScheduler` | `ProportionalSelector` | `ConstTargetBitrate`, read once |
| `DynamicTargetBitrateScheduler` | `DynamicTargetSelector` (wraps `ProportionalSelector`) | `RandomTargetBitrate`, re-read every 25 ms |

Generic parts, reusable beyond this task: the engine, the optional `RefreshPeriod()`/`Refresh()`
hook (defaults to "never", so static policies pay nothing), `ProportionalSelector` (any number of
tunnels, any weights including zero, live `SetTargets`), and `DynamicTargetSelector` (any helper,
configurable period). Specific to the task: the three wrapper classes, the 25 ms default, the
1 hour cap on the period, and `main` hard-coding the Step 3 scheduler.

Code lives in `include/scheduler/` and `src/scheduler/`; tests in `tests/components/scheduler/`;
the latency tool in `tools/latency_bench.cpp`. In Steps 2 and 3 the tunnel count comes from the
helper's vector size (4); `RoundRobinScheduler` takes it as a constructor argument (default 4).
Tunnel ids are the indexes 0 to N-1.

## 2. Scheduling decisions

### Step 1: round robin

`RoundRobinSelector::SelectTunnel` returns a counter modulo N and increments it. It ignores
packet size, which is what the spec describes ("0, 1, 2, 3, 0, ..."). The tunnel is chosen on the
dispatcher thread in dispatch order, so the counter is a plain member and the sequence is exact
even with many producers. The alternative of an atomic counter in `Enqueue` would pick the tunnel
on producer threads, and then the order of picks and the order of sends could differ.

### Step 2: proportional selection (`ProportionalSelector`)

Code: [proportional_selector.h](include/scheduler/proportional_selector.h),
[proportional_selector.cpp](src/scheduler/proportional_selector.cpp).
`ConstTargetBitrateScheduler` queries `ConstTargetBitrate` once in its constructor and gives the
targets to the selector.

Tunnel i's target `w_i` (kbps) is its weight. Only ratios matter: tunnel i should carry the share
`w_i / W` of all bytes, with `W = Σ w`. For 2000/4000/8000/16000 kbps that is 1/15, 2/15, 4/15,
8/15.

The rule: a packet of size `L` goes to the tunnel with the lowest `(s_i + L) / w_i`, where `s_i`
is the bytes assigned to tunnel i so far. Ties go to the lowest index, a tunnel with target 0 is
never chosen, and the winner's `s_i` grows by `L` immediately.

- Load relative to target. `s_i / w_i` measures how much of its share a tunnel has used; with a
  perfect split every value would equal `S / W`. The obvious alternative, most absolute headroom
  `w_i·t - s_i`, fails at our input rate. Input is below the 30 Mbps target sum (8 to 20 Mbps
  measured). At the 12 Mbps measured in Step 1, headroom-greedy gives tunnels 0 and 1 nothing and
  splits 2:10 between tunnels 2 and 3; the lower the input, the more of it goes to the largest
  tunnel alone. Above the target sum it spreads the surplus evenly instead of proportionally.
- Look-ahead (`+ L`). One packet moves a tunnel's load by `L / w_i`, eight times further on the
  2000 kbps tunnel than on the 16000 kbps one. Scoring the state after the packet stops a small
  tunnel that is slightly behind from taking a 1400 B packet and overshooting. The bound below
  comes from this term. Tradeoff: plain `s_i / w_i` has a tighter overshoot bound for the largest
  tunnel; look-ahead is tighter for the small ones.
- Exact integers. `is_less_loaded(a, b, L)` compares `(s_a + L)·w_b < (s_b + L)·w_a`, which is
  the division form because the weights are positive. No floating point, so results are identical
  on every run and the tests assert exact sequences. Kbps and bytes never meet.

Bound. After every packet, with `S = Σ s`, `N` tunnels and `L_max` the largest packet size:

```
over:   s_i - w_i·S/W  ≤  (N - 1)·L_max·w_i / W
under:  w_i·S/W - s_i  ≤  (N - 1)·L_max·(W - w_i) / W
```

Proof sketch:
1. Let i be the chosen tunnel. For every tunnel j with `w_j > 0`,
   `(s_i + L)/w_i ≤ (s_j + L)/w_j`.
2. Multiply by `w_j` and sum over j: `(s_i + L)·W / w_i ≤ S + N·L`. The chosen tunnel's
   look-ahead load is at most the weighted mean.
3. With `s'_i = s_i + L` and `S' = S + L`: `s'_i ≤ w_i·(S' + (N - 1)·L) / W`, the overshoot bound.
4. A tunnel that was not chosen keeps `s_j` while its ideal grows, so its overshoot only shrinks.
   By induction from zero the bound holds for every tunnel after every packet.
5. The undershoot bound follows from `s_i = S - Σ_{j≠i} s_j`.

For the Step 2 targets, tunnel 3 can be at most 1.6·`L_max` over its share; the worst case we
found with adversarial size orders was about 1.55·`L_max`. Because the bound holds for every prefix of the dispatch stream,
the split is accurate over any window, not only on average.

Worked example, weights 1:2:4:8 and 1000 B packets, score `(s_i + 1000) / w_i`:

| Packet | t0 | t1 | t2 | t3 | Chosen |
|---|---|---|---|---|---|
| 1 | 1000 | 500 | 250 | **125** | t3 |
| 2 | 1000 | 500 | **250** | 250 | t2 (tie, lower index) |
| 3 | 1000 | 500 | 500 | **250** | t3 |
| 4 | 1000 | 500 | 500 | **375** | t3 |
| 5 | 1000 | **500** | 500 | 500 | t1 (three-way tie) |

After 15 packets the counts are exactly 1/2/4/8, and again at every multiple of 15
(`EqualSizes_EveryFifteenPacketsSplitOneTwoFourEight`).

### Step 3: dynamic targets (`DynamicTargetSelector`)

Code: [dynamic_target_selector.cpp](src/scheduler/dynamic_target_selector.cpp),
`ProportionalSelector::SetTargets`, and the refresh hook in `DispatchingScheduler`.

Who polls. The dispatcher thread itself. When the selector's `RefreshPeriod()` is non-zero,
`take_batch` waits with `cv.wait_until(next_refresh, pred)` instead of an untimed `wait`, and
`refresh_if_due` calls `Refresh()` at the first batch boundary after the deadline, before the
batch it just took is sent. It also runs when no packets arrive. The helper, the selector and the
counters therefore stay on one thread, with no atomics and no extra thread to start and join.

We rejected a poller thread that publishes a fresh selector through `std::atomic_load` /
`atomic_store` on a `shared_ptr`. C++17 has no `std::atomic<shared_ptr>`, libstdc++ implements
those free functions with a global pool of mutexes (`_Sp_locker`), so a lock would still be taken
on every packet, and the
poller's one advantage (a slow helper cannot delay sends) does not apply because the helper takes
microseconds. We also rejected checking the clock inside `SelectTunnel`, because then nothing is
queried while there is no traffic. The cost of our choice is about 40 wake-ups per second when
idle, measured at 0.2% of one core.

A failed refresh keeps the old targets. That covers the helper throwing and an empty, all-zero or
wrong-size vector. `Refresh()` throws without changing state, and the dispatcher logs it and
counts it in `DispatchStats::m_refresh_failures`.

What happens to the counters when targets change. Identical targets skip the update, so constant
targets behave exactly like Step 2. Changed targets go through `SetTargets`, which keeps each
tunnel's deviation from its ideal share, in bytes (`carried_bytes`):

```
s_i' = w_i'·S/W'  +  (s_i - w_i·S/W)        (S = Σ s, W = Σ w)
```

Why the error stays bounded: while targets are constant, a tunnel's deviation changes by exactly
(bytes it was sent) minus (its ideal share of the bytes sent), and a change leaves the deviation
untouched. Summed over the run, the current deviation equals the tunnel's actual bytes minus its
time-weighted ideal bytes, and the selection rule keeps it around (N - 1)·`L_max` however many
changes there are. The tight Step 2 constant is not proven across a change: a carried lead can
briefly exceed the new, smaller bound of a tunnel whose share shrank, and the rule then skips that
tunnel until the ideal catches up.

We tried two simpler rules first. Measured with the scenarios of
`TargetsChangingEveryRefresh_LongRunShareFollowsTargets` (4000 windows of 25 ms, targets changing
every window, sizes 100 to 1200 B), worst tunnel's long-run error:

| Rule on change | Drift ±20 kbps, 37 pkt/window | Drift, 5 pkt/window | Random redraw, 37 pkt/window | Random redraw, 5 pkt/window |
|---|---|---|---|---|
| Reset counters to 0 | -22.4% (tunnel 0) | -100% (tunnel 0) | 0.13% | 0.88% |
| Rescale `s_i·w_i'/w_i` | 0.021% | 0.14% | 0.13% | 0.96% |
| Carry byte deviation (chosen) | 0.0067% | 0.050% | 0.0008% | 0.028% |

Resetting is biased. With all counters at zero, the look-ahead serves the largest tunnel first,
and tunnel 0 (weight 1 of 15) gets its first packet only as the 12th. A window of 37 packets ends
before its lag is repaid, and the reset then forgets the lag, every window. Rescaling keeps each
tunnel's normalized lead but multiplies its byte deviation by `w'/w` at every change, so the error
does a random walk that grows with the square root of the number of changes.
The test asserts below 0.2% for all four scenarios; both the reset and the rescale rules fail
it.

Costs of the chosen rule: after a change, a tunnel that is behind gets a short burst until it
catches up (bounded by its deviation); if its debt exceeds its whole new share, the counter is
clamped to 0 and the rest is forgiven; integer division loses at most 1 byte per tunnel per
change; and the counters become a ledger rather than bytes sent (`DispatchStats` still counts the
real bytes). A tunnel whose new target is 0 is set to 0 and loses its deviation; a tunnel
enabled from 0 starts exactly at its ideal share.

## 3. Concurrency and lifecycle

| Thread | Count | Touches |
|---|---|---|
| Producers (`PacketGenerator`) | one per config entry | `Enqueue` only |
| Dispatcher | exactly one, started by `Start()` | the selector, the helper (after construction), `SendPacket`, dispatcher-side counters |
| Main | one | construction, `Start`, `Stop`, `GetStats` |

`m_mutex` guards the queue, the `m_started`/`m_stopping` flags and the producer-side counters
(`m_enqueued`, `m_rejected`, `m_undelivered`). The sent and failure counters, the per-tunnel
statistics and all selector state are written only by the dispatcher, and `GetStats()` reads them
after `Stop()`, where the join provides the ordering. There are no atomics anywhere in the
scheduler code.

`Enqueue` locks, pushes the `shared_ptr` onto the deque, increments `m_enqueued`, unlocks, then
calls `notify_one()`. Notifying after unlocking means the woken dispatcher does not immediately
block on the mutex. Producers never wait on a send: the critical section is one `push_back`.

`dispatch_loop` repeats three steps. `take_batch` waits on the condition variable with the
predicate `m_stopping || !m_queue.empty()` and swaps the whole deque into a local batch, so the
lock is held once per batch instead of once per packet. `refresh_if_due` runs the 25 ms refresh
if its deadline has passed, keeping a fixed cadence and skipping missed ticks. Then `send_one`
selects a tunnel and calls `SendPacket` for each packet with the lock released. A wake-up cannot
be lost: the predicate is evaluated under the mutex, and both `Enqueue` and `Stop` change state
under the same mutex before notifying, so a notification sent while the dispatcher is busy is seen
at its next predicate check. Spurious wake-ups loop inside the predicate wait.

The queue is unbounded. The spec forbids holding or dropping packets, and a bound would need one
of the two (or blocking producers, which the spec's real-time framing argues against). The price
is that memory grows if sends stall.

Lifecycle:
- `Start()` launches the dispatcher. A second call, or a call after `Stop()`, is ignored.
- `Stop()` sets `m_stopping`, notifies, and joins. The dispatcher exits only when stopping and
  the queue is empty, so every queued packet is sent first. `Stop()` is idempotent and the
  destructor calls it.
- Shutdown order in `main`: generators stop first (no more producers), then `scheduler->Stop()`
  drains.
- Subclassing rule (R1): the base destructor joins the dispatcher after subclass members are
  already destroyed, so a subclass must not own state the dispatcher uses. Per-policy state lives
  in the selector, which the base owns and destroys after the join. The concrete schedulers are
  `final` and only forward constructor arguments.

The only paths where a packet is not sent are bugs or precondition violations, and each is logged
at ERROR and counted:

| Case | Counter | Can it happen in `main`? |
|---|---|---|
| `Enqueue` after `Stop()` | `m_rejected` | No, generators stop first |
| Null packet | `m_rejected` | No |
| Selector throws or returns an invalid tunnel id | `m_send_failures` | No, selector bug |
| `SendPacket` throws | `m_send_failures` | No, the provided sink does not throw |
| `Stop()` without `Start()` | `m_undelivered` | No (sending on the caller's thread would break the single-thread rule) |

Preconditions that are documented but not enforced (R2): `Start`/`Stop` must not be called
concurrently with each other, and `GetStats()` is only valid after `Stop()`. Neither happens in
`main`.

## 4. Correctness and validation

93 unit tests pass: 61 for our code and 32 provided. Ours:

| Suite | Tests | What it shows |
|---|---|---|
| `DispatchingSchedulerTest` | 19 | FIFO order; exactly-once delivery under 8 producers; `SendPacket` on one non-producer thread; producers not blocked by a slow send; `Stop` drains queued packets and races producers safely; lifecycle edge cases; failure counting; refresh on the dispatcher thread, without traffic, never with a 1 hour period |
| `RoundRobinSelectorTest`, `RoundRobinSchedulerTest` | 4 + 3 | exact 0,1,2,3 sequence; size ignored; balanced and exactly-once under concurrency |
| `ProportionalSelectorTest` | 14 | exact sequences; the over and under bound after every packet for a smooth size sequence and five adversarial ones; zero targets; `SetTargets` arithmetic, clamping and invalid input |
| `ConstTargetBitrateSchedulerTest` | 5 | helper queried once; the bound over the dispatch order with 8 producers |
| `DynamicTargetSelectorTest` | 8 | unchanged targets keep counters; changed targets carried; bad refreshes leave state intact; long-run share under per-refresh changes |
| `DynamicTargetBitrateSchedulerTest` | 5 | helper re-queried on the dispatcher thread; split follows new targets; failed refreshes counted with all packets sent; exactly-once under concurrency |
| `RandomTargetBitrateTest` | 3 | consecutive calls differ; a seed replays; values in range |

How the tests are built:
- Exactly-once is checked by pointer identity, because `Packet::m_id` is per generator and not
  unique (B4).
- `RecordingTunnelManager` records the tunnel, packet and thread of every send and can block
  sends, which lets tests hold the dispatcher inside a send so the queue state is known without
  sleeps.
- No test asserts on timing. Timeouts only turn a hang into a failure.
- Mutation checks: each of these breaks at least one test: a target-blind selector, removing the
  look-ahead, resetting counters on change, resetting on every refresh, and refreshing on every
  batch.
- The scheduler suites pass 20 to 50 shuffled repeats, and ThreadSanitizer reports nothing over 20
  shuffled repeats and full runs of `interview-scheduler` and `latency-bench`.

Measured runs of `./build/src/interview-scheduler` (default build, debug logging, 20 s):

| Step | Sent / enqueued | Split |
|---|---|---|
| 1 | 53698 / 53698 | packets 13425 / 13425 / 13424 / 13424 |
| 2 | 88145 / 88145 | bytes 1 : 2.0000 : 4.0003 : 8.0006; tunnel 3 was 477 B over ideal (bound 2240 B) |
| 3, fixed targets (before the B1 fix) | 77932 / 77932 | byte error -248 / +68 / +147 / +33 B; overshoot bounds 742 / 1386 / 1622 / 450 B, undershoot bound for tunnel 0 about 3460 B |
| 3, as submitted (after the B1 fix) | 33655 / 33655 | refresh_failures 0; bytes 4.55 / 4.45 / 4.48 / 4.44 MB, about equal because targets redrawn uniformly every 25 ms average out |

With changing targets the binary's totals average over hundreds of target sets, so they cannot
show adaptation. For that we ran a scratch harness (not in the repo) with `main`'s pipeline, the
fixed helper and wrappers that log every target change and every send in order, all on the
dispatcher thread. With 10 s of generation (about 15.5 s until the generators stopped and the
queue drained, see B7) it saw 620 refreshes, every one a change, sent 34666 of 34666 packets, and
each tunnel's bytes were within +234 / +76 / +57 / -366 B of the time-weighted ideal (about
4.8 MB each, at most 0.008%).

One provided test is flaky: `RandomPacketGenerationLogicTests.ConsistentRNGSeeding` expects two
independently seeded generators to draw different packet sizes, and they collide about 0.3% of
the time (6 in 2000 runs, B9). We left it unchanged.

## 5. Performance

Per packet, a producer takes `m_mutex` for one `push_back` and a counter increment, then notifies.
The dispatcher takes the lock once per batch, not per packet. Selection is O(N) integer
multiplications with no allocation. With N = 4 this is far from a bottleneck at 1500 pkt/s
(estimated: the selection costs nanoseconds per packet).

Latency, enqueue to `SendPacket`, from `tools/latency_bench.cpp`. It runs `main`'s pipeline with an
`IScheduler` decorator that stamps each packet just before `Enqueue` (so the producer's wait on
the lock is included) and a tunnel manager wrapper that stamps it on entry to `SendPacket`.
Measured, 20 s requested, debug logging. The rate is packets divided by the time from first
enqueue to last send (about 28 s, because generator shutdown takes several seconds, B7):

| Build | Packets | Avg rate | mean | p50 | p90 | p99 | p99.9 | max (µs) |
|---|---|---|---|---|---|---|---|---|
| default (no `-O`) | 55673 | 1988 pkt/s | 30.1 | 33.8 | 41.0 | 68.3 | 140.7 | 309.6 |
| Release (`-O3`) | 61517 | 2117 pkt/s | 27.3 | 30.8 | 37.9 | 59.9 | 122.6 | 393.7 |

Optimization barely changes the numbers, so latency is dominated by waking the dispatcher (a futex
wake and a context switch), not by the queue or the selector. The tail is consistent with OS
scheduling jitter and with a packet waiting behind a batch or a refresh; we did not break it down
further. The bench's own bookkeeping adds a mutex-guarded map operation (estimated at about
100 ns) per enqueue and per send.

CPU, measured over whole-process runs including the generators and logging: Step 2 used 0.77 s
user + 1.38 s sys over 21 s at about 4400 pkt/s (about 10% of a core); Step 3 after the B1 fix
used 0.38 s user + 0.89 s sys over 24.7 s at about 1680 pkt/s (about 5%; the wall time includes
generator shutdown, B7). When idle, the Step 3 dispatcher wakes about 40 times per second for the
refresh, measured at 0.2% of one core.

Likely bottlenecks, in order: the single dispatcher if `SendPacket` became slow (sends are
serialized by design, and the queue then grows), logging inside the sink at trace level, and
memory if the dispatcher falls behind for a long time.

Not measured: latency at exactly 1500 pkt/s, and runs on native Linux instead of WSL2. The input
rate of the provided generators is erratic and not controllable (B2 lets a generator run with
0 ms delays, B7 stalls one for seconds); we measured between about 1680 and 4400 pkt/s across
runs.

## 6. Limitations

- Ratios, not absolute bitrates. Input (about 8 to 20 Mbps measured) is below the Step 2 target
  sum of 30 Mbps, so each tunnel gets its share of the bytes but only 27 to 68% of its absolute
  target. Meeting absolute targets would require holding packets.
- Packet sizes differ per tunnel. The look-ahead penalizes a large packet more on a small tunnel,
  so in Step 2 the average size rose from about 455 B on tunnel 0 to 616 B on tunnel 3. Bytes stay
  proportional; packet counts do not.
- The refresh runs at batch boundaries. A long batch (backlog or slow sends) delays it, and the
  whole batch uses the older targets.
- Timing behaviour without a test: the 25 ms cadence under load, skipping missed ticks, and the
  first refresh one period after `Start()`. Testing these deterministically needs an injectable
  clock. The idle measurement is the only evidence for the cadence.
- Overflow is documented, not checked. The comparison multiplies a tunnel's bytes by a target and
  overflows after about 1.15e15 bytes on one tunnel at 16000 kbps. The deviation carry multiplies
  a target by the total bytes over all tunnels, with the same order of limit.
- Selector bytes are charged before `SendPacket`, so a send that throws still counts in the
  selector but not in `DispatchStats`. The provided sink never throws.
- Targets are not range-checked against the spec's 1000 to 10000 kbps. Partly zero vectors are
  accepted; empty, all-zero or wrong-size ones are refresh failures.
- The queue is unbounded, and the preconditions in section 3 (R2) are not enforced.

Issues found in provided code. B1 (`RandomTargetBitrate` re-seeded `mt19937(42)` per call) was
fixed with the owner's OK: it now keeps one `std::mt19937_64` seeded from `std::random_device`,
with an explicit-seed constructor for replay, and `main` logs the seed. The rest are reported and
not changed:
- B2: `GetNextPacketDelay` truncates to whole milliseconds, so at the configured 1200 pkt/s a
  delay of 0.83 ms becomes 0 and the generator spins. Together with B7 this makes the input rate
  erratic (about 1680 to 4400 pkt/s measured; configured 1200 + 800, above the spec's 1500).
- B3: the `PacketGeneratorManagerTests` config nests generators under a map, so those tests run
  zero generators.
- B4: packet ids are per generator, not unique.
- B5: the docs say `vector<int>` and sizes 100 to 1200 B; the code uses `vector<uint64_t>` and
  32 to 1400 B.
- B6: an unknown generator type leaves a null logic pointer that is dereferenced later.
- B7: generator shutdown can take seconds, because a low random rate means a long sleep.
- B8: the build docs give the wrong binary path.
- B9: the flaky RNG test above.

With more time: an injectable clock for the timing tests, a controllable input rate for
measurements at exactly 1500 pkt/s, measurements on native Linux, a bounded queue with
backpressure if the "never hold or drop" requirement could be traded off, and a shared helper to
shorten the concurrent-producer tests.
