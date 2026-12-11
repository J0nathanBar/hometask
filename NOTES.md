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
4. **Proportional algorithm (Steps 2/3).** Candidates: deficit/byte-credit based,
   smooth weighted round robin, lowest sent/target ratio.
5. **How to handle bug B1** (RandomTargetBitrate never changes) for Step 3.
6. **What's in the submission ZIP** (CLAUDE.md, NOTES.md, .claude/?).
7. **Git workflow.** Step 1 uses branch `step1-round-robin` with one commit per plan item.
   Still open: how steps get merged.
8. **Absolute vs ratio targets.** Targets sum to 22–30 Mbps vs ~6.7 Mbps input (estimated
   from spec, not measured), so tunnels will always be under target. Aim for ratios?

Step 1 decision list with options: `plans/step1_round_robin.md`.

## Scope of editable code

- Allowed: `include/scheduler/` (new files), `src/scheduler/`, `src/main.cpp` (TODO),
  `src/CMakeLists.txt` (CORE_SRC_FILES), new tests under `tests/components/scheduler/`,
  new mocks under `tests/mocks/`, `SOLUTION.md`, `README.md`, `NOTES.md`.
- Protected (deny rules in `.claude/settings.json`): all other provided code, existing tests
  and mocks, configs, scripts, hooks, docs, root CMakeLists. Changing them needs explicit OK.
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

- **B1** `RandomTargetBitrate::GetTargetBitrateKbps` recreates `mt19937(42)` per call → returns
  the same vector every time. Step 3's 25 ms re-query never sees a change.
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

Commits on `step1-round-robin`: dispatcher `f2b781b`, RR `8628c99`, main wiring `a0d419e`.

- Unit tests (measured): 11 `DispatchingSchedulerTest` + 7 `RoundRobin*` tests, 50 in total,
  all passing. They cover FIFO order, exact RR sequence, exactly-once delivery by pointer under 8
  concurrent producers, SendPacket on one non-producer thread, lifecycle edge cases, and send
  failures.
- TSan (measured): scheduler tests ×20 repeats, plus a full 20 s `interview-scheduler` run.
  0 reports.
- `./build/src/interview-scheduler` with `configs/default.yaml`, 20 s (measured, one run):
  - enqueued=53698, sent=53698, send_failures=0, rejected=0, undelivered=0.
  - Per tunnel: 13425 / 13425 / 13424 / 13424 packets, about 7.55 MB each.
  - Input is about 2685 pkt/s and about 12 Mbps, well above the spec's 1500 pkt/s (consistent
    with B2).
  - CPU for the whole process: 0.45 s user + 1.09 s sys over 20 s wall, about 7% of one core.
    That includes the generators and debug logging; the scheduler alone was not isolated.

## Pending / new issues

- `tests/CMakeLists.txt` is still deny-listed, so the strict-warnings hook for
  `tests/components/scheduler/*.cpp` is not wired yet. Those files were checked once by hand
  with the strict flags and came out clean.
- The provided `.clang-tidy` has `AnalyzeTemporaryDtors`, which clang-tidy 18 rejects. It prints
  an error on every lint but doesn't fail it. Reported, not changed.
- CLAUDE.md gives the binary as `./build/interview-scheduler`; the real path is
  `./build/src/interview-scheduler`.
- `build-tsan/` is not in `.gitignore`.
