# Step 1 work plan: Round Robin Scheduler

Input for a plan-mode session. Read `CLAUDE.md` and `NOTES.md` first.
**Nothing in this file is decided.** Every item under "Decisions" must be presented to the user
with its options and tradeoffs, and the user's choice recorded in `NOTES.md` before coding.
Items marked "Suggested" are a starting point for that discussion, not a decision.

## Goal

`RoundRobinScheduler : IScheduler` in `include/scheduler/round_robin_scheduler.h` and
`src/scheduler/round_robin_scheduler.cpp`. Packets go to tunnels 0,1,2,3,0,1,… via
`ITunnelManager::SendPacket`. Wire it into `src/main.cpp`.

Hard requirements:
- Many producer threads call `Enqueue` concurrently.
- Only one thread ever calls `SendPacket`.
- No packet is held back or dropped, including at shutdown.
- Low latency, low CPU, little lock contention at about 1500 pkt/s.

Step 1 is also where the shared machinery (queue, dispatcher thread, lifecycle) gets built.
Steps 2 and 3 should only need to replace the tunnel-selection policy. Most of the decisions
below matter because of that.

## Decisions

### D1. Code structure: reuse across the three steps
- **A) Base class plus a hook (template method).** A base class owns the queue, the
  dispatcher thread and the lifecycle. It has a virtual `select_tunnel(const Packet&)`, and
  each step is a subclass.
  - Good: little code, and the dispatcher is written once.
  - Bad: inheritance couples the steps, and testing the policy alone needs a subclass.
- **B) Composition.** A `DispatchingScheduler` owns the queue and thread and holds an
  `ITunnelSelector` strategy. `RoundRobinScheduler` is either a thin wrapper or a factory.
  - Good: the policy can be unit-tested with no threads, and SOLUTION.md can explain it
    cleanly.
  - Bad: one more interface and file. The required file name `round_robin_scheduler.h`
    must still exist and do the round-robin.
- **C) Three independent classes.**
  - Good: the simplest to read.
  - Bad: the concurrency code is copied three times, so three places can have bugs.
- Suggested: A or B. B makes deterministic tests easier in Step 3.

### D2. Lifecycle (who starts and stops the dispatcher thread)
`IScheduler` has only `Enqueue`, and no existing code calls Start/Stop on the scheduler.
- **A) Start in the constructor; drain and join in the destructor and in a concrete `Stop()`.**
  The interface stays as it is.
  - Bad: a thread starts inside a constructor, and the object can't be built without a
    running thread.
- **B) Explicit `Start()`/`Stop()` on the concrete class only.** `main` calls them.
  - Good: the interface is untouched and startup is explicit.
- **C) Add `Start()`/`Stop()` to `IScheduler`.**
  - Needs edits to `include/scheduler/abstract/i_scheduler.h` and
    `tests/mocks/mock_scheduler.h`. Both are protected by deny rules, so this needs the
    user's explicit OK.
- Whichever is chosen:
  - The destructor must stop and join if the user forgot to (it must never crash with a
    joinable thread).
  - `Stop()` must be safe to call more than once.
  - The shutdown order in main must be: `packet_manager->Stop()` (no more producers), then
    `scheduler->Stop()` (drain, then join).

### D3. Where the tunnel is chosen
- **A) On the dispatcher thread, when the packet is taken off the queue.**
  - The selector state is used by one thread only, so it needs no atomics or locks.
  - Step 3's 25 ms refresh fits naturally in the same loop.
  - Order is the global FIFO order of the queue.
- **B) In `Enqueue`, on the producer thread.** The packet and its tunnel id are queued
  together.
  - Needs an atomic counter for RR, and a lock or atomics for the state in Steps 2/3.
  - Contention grows with every policy that holds state.
- Suggested: A. Note that B also moves work onto the producers' threads.

### D4. The queue between producers and dispatcher
CLAUDE.md rules out lock-free structures unless the user asks.
- **A) `std::mutex` + `std::condition_variable` + `std::deque<shared_ptr<Packet>>`,
  unbounded.**
- **A′) Same, but the dispatcher swaps the whole deque out under the lock** and sends the
  batch with the lock released.
  - The lock is held for O(1) time per wakeup, which gives very little contention.
- **B) A bounded ring buffer.** When it is full a producer must either block or drop.
  Dropping is forbidden, and blocking stalls the generators. Not a good fit.
- **C) One queue per producer, merged by the dispatcher.** Lower contention, but more
  complex, and it isn't needed at 1500 pkt/s.
- Unbounded is required by the no-drop rule. Its risk is that memory grows without limit if
  the dispatcher falls behind; record that as a limitation.
- Suggested: A′.

### D5. How the dispatcher waits for work
- **A) `cv.wait` with a predicate.** No busy spinning and almost no CPU when idle. The
  predicate handles spurious wakeups.
- **B) Polling with `sleep_for`.** Simpler, but every packet waits up to the poll interval
  and the loop burns CPU. Rejected by the focus on latency.
- **Notify policy:**
  - `notify_one` on every `Enqueue`: simple.
  - Notify only when the queue goes from empty to non-empty: fewer system calls, but easy to
    get subtly wrong.
  - Suggested: notify every time. Measure before optimizing.
- **Plan for Step 3 now.** It needs a wakeup every 25 ms, so build the loop around
  `wait_until(deadline, predicate)` with an optional deadline. Step 1 passes "no deadline".

### D6. Shutdown and pending packets
- Stop sets a flag under the mutex, notifies, and the dispatcher keeps sending until the queue
  is empty, then exits. Join after that.
- **What happens on `Enqueue` after `Stop()`?** Options:
  - accept and queue it (then it is lost if no one drains again)
  - send it synchronously (this breaks the single-thread rule)
  - log an error and count it
  - document it as a precondition violation and assert
  - Any choice other than "can't happen" is technically a drop, so decide and document it.
- **If `SendPacket` throws on the dispatcher:** an uncaught exception calls
  `std::terminate`. Options:
  - catch, log and continue (that packet counts as lost)
  - let it terminate
  - Decide, and write the choice down.

### D7. Number of tunnels
- **A) Constant 4.**
- **B) Constructor parameter**, validated to be > 0.
- **C) The size of `GetTargetBitrateKbps()`.** RR doesn't otherwise need the helper.
- Suggested: B (default 4). Steps 2/3 will check it against the helper's vector size.

### D8. Counters and observability
- Per-tunnel packet and **byte** counters, kept on the dispatcher thread.
  - Bytes are useless for RR but required in Steps 2/3.
  - They give tests and SOLUTION.md real numbers.
- Plus total enqueued and total sent.
- How tests or main read them:
  - **A) After `Stop()` only.** No synchronization needed: join happens-before the read.
  - **B) Live**, which needs atomics or a lock.
- Suggested: A, plus a single summary log line when stopping.
- Don't log per packet above trace level in the hot path. `TunnelManager` already logs each
  send at trace level.

### D9. Choosing the scheduler in `main.cpp`
- **A) Hard-code RR for now.**
- **B) Command-line argument.**
- **C) A config key.** `configs/` is protected, so this needs the user's OK.
- This only matters once Step 2 exists, but pick a shape that won't need rework.

## Keep in mind for Steps 2 and 3

- The selection hook needs the packet (its size) and the current time:
  `select_tunnel(const Packet&, time_point now)`. Pass the time in (or inject a clock) so
  Step 3 can be tested without real time.
- The dispatcher loop must support a periodic task (refreshing the targets every 25 ms) next
  to the packet work. Don't call `GetTargetBitrateKbps()` once per packet.
- With batch draining (A′), check that the 25 ms refresh isn't delayed too long by a big
  batch. At these rates a batch is small.
- Targets add up to far more than the input (about 6.7 Mbps of input against 22–30 Mbps of
  targets, calculated from the spec, not measured). Steps 2/3 can realistically only match the
  ratios. That's open question 8 in NOTES.md.
- Known bugs in the provided code that affect this work:
  - **B2:** the real input rate is probably far above 1500 pkt/s.
  - **B4:** packet ids are not unique, so tests should identify packets by pointer.

## Implementation order (one concern per commit; the pre-commit hook must pass)

0. Record the D1–D9 decisions in `NOTES.md`. Create a working branch if the user wants one.
1. `tests/mocks/mock_tunnel_manager.h` (gmock). Possibly also a recording fake that stores
   `(tunnel_id, packet ptr, thread id)` under a mutex, which is easier to use from the
   dispatcher thread than gmock expectations.
2. Shared dispatcher infrastructure (as chosen in D1/D2/D4/D5/D6), with its own tests.
3. The round-robin policy and `RoundRobinScheduler`, with tests.
4. Add the new `.cpp` files to `CORE_SRC_FILES` in `src/CMakeLists.txt`, in the same commit as
   the files.
5. Wiring in `main.cpp` and the shutdown order. Run `./build/interview-scheduler` and record the
   summary counters.
6. A ThreadSanitizer build and test run (command in `NOTES.md`). Record the result.
7. Update `NOTES.md`: decisions made, measured numbers, new issues. Keep a "Step 1" note that
   SOLUTION.md can reuse later.

## Tests (deterministic: no sleeps, no assertions that depend on timing)

The synchronization point is `Stop()`: after it returns, every send has finished, so the test
can assert on the results.

- A single producer sending N packets gets tunnel ids 0,1,2,3,0,… in enqueue order.
- Each tunnel receives N/4 packets (±1 when N isn't a multiple of 4).
- K producer threads × M packets each: every packet is sent exactly once. Check by pointer
  identity, using a set of size K·M with no duplicates.
- Every `SendPacket` call comes from the same thread id, and it isn't any producer's thread.
- `Stop()` with packets still queued sends all of them before returning.
- `Stop()` twice, a destructor with no `Stop()`, and zero packets: no crash, no hang.
- (Depending on D6) behaviour of `Enqueue` after `Stop()`.
- All of the above also pass under TSan.

## Definition of done

- Every D1–D9 decision is recorded in `NOTES.md`, with the options that were rejected.
- Build, lint and the unit tests pass through the pre-commit hook. The TSan run is clean.
- `main` runs for the configured time with RR, and shuts down with every enqueued packet sent.
  This is checked against the counters, and the numbers are recorded.
- Every atomic or memory_order used has a one-line comment justifying it.
