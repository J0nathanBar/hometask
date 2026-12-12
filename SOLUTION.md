# SOLUTION

Technical walkthrough of the packet scheduler. Work in progress: only the sections marked done
are written.

## 1. Architecture and data flow

TBD.

## 2. Scheduling decisions

### Step 1: round robin

TBD.

### Step 2: proportional selection (`ProportionalSelector`)

Code: `include/scheduler/proportional_selector.h`, `src/scheduler/proportional_selector.cpp`.
`ConstTargetBitrateScheduler` queries `ConstTargetBitrate` once in its constructor and passes
the targets to the selector. The selector runs only on the dispatcher thread, so it uses no
locks.

**Weights.** Tunnel i's target `w_i` (kbps) is used as its weight. Only ratios matter: tunnel i
should carry the share `w_i / W` of all bytes, with `W = Σ w`. For 2000/4000/8000/16000 kbps the
shares are 1/15, 2/15, 4/15, 8/15.

**Rule.** A packet of size `L` goes to the tunnel with the lowest `(s_i + L) / w_i`, where
`s_i` is the number of bytes assigned to tunnel i so far. Ties go to the lowest index. A tunnel
with target 0 is never chosen. The chosen tunnel's `s_i` grows by `L` straight away, so the next
packet sees the new totals.

Why it is built this way:

- **Load relative to target, not absolute headroom.** `s_i / w_i` measures how much of its share
  a tunnel has used. If every tunnel had exactly its share, every value would equal `S / W`. The
  obvious alternative, sending to the tunnel with the most absolute headroom
  `w_i·t − s_i`, fails at our input rate. We measured 8–20 Mbps of input against a 30 Mbps
  target sum. Under that load, headroom-greedy settles at tunnels 0 and 1 getting nothing and
  tunnels 2 and 3 splitting 2:10 instead of 4:8. Above the target sum it spreads the surplus
  evenly instead of in proportion.
- **Look-ahead (`+ L`).** The score is the load *after* taking the packet. One packet of `L`
  bytes moves a tunnel's load by `L / w_i`, which is 8 times as far on the 2000 kbps tunnel as
  on the 16000 kbps one. Scoring after the packet stops a small tunnel that is slightly behind
  from taking a 1400 B packet and overshooting by a lot. This is where the bound below comes
  from.
  - Tradeoff: plain `s_i / w_i` has a tighter overshoot bound for the *largest* tunnel,
    `L·(W − w_i)/W`. Look-ahead is tighter for the small tunnels.
  - Side effect: small-target tunnels end up with smaller packets on average. In a 20 s run the
    average was about 455 B on tunnel 0 and 616 B on tunnel 3. Bytes, which is what bitrate
    measures, stay proportional. Packet counts do not.
- **Integer cross-multiplication.** `is_less_loaded(a, b, L)` checks
  `(s_a + L)·w_b < (s_b + L)·w_a`. Because the weights are positive, this is the same
  comparison as the division form. It has no floating point, so results are exact and the same
  on every run (the tests assert exact sequences). Kbps and bytes never need converting. The
  products overflow after about `2^64 / max(w)` bytes on one tunnel, about 1.15e15 B at
  16000 kbps. That limit is documented, not checked (D12).

**Bound.** After every packet, with `S = Σ s`, `N` tunnels and `L_max` the largest packet size:

```
over:   s_i − w_i·S/W  ≤  (N − 1)·L_max·w_i / W
under:  w_i·S/W − s_i  ≤  (N − 1)·L_max·(W − w_i) / W
```

For the Step 2 targets, tunnel 3 can be at most 1.6·`L_max` over its share. The reviewer's worst
measured case was about 1.55·`L_max`, so the bound is nearly tight.

Proof sketch:
1. Let i be the chosen tunnel. For every tunnel j with `w_j > 0`,
   `(s_i + L)/w_i ≤ (s_j + L)/w_j`.
2. Multiply by `w_j` and sum over j: `(s_i + L)·W / w_i ≤ S + N·L`.
3. Write `s'_i = s_i + L` and `S' = S + L`. Then `s'_i ≤ w_i·(S' + (N − 1)·L) / W`, which is
   the overshoot bound for i.
4. Tunnels that were not chosen keep `s_j` while `S` grows, so their overshoot only shrinks.
   By induction from zero, the bound holds for every tunnel after every packet.
5. The undershoot bound follows: `s_i = S − Σ_{j≠i} s_j`, and each `s_j` is bounded above.

So every prefix of the dispatch stream stays within a couple of packets of the ideal split. The
same holds for any window of the stream, not just the long-run average. The tests check both
bounds after every packet. They use a smooth sequence of sizes and five adversarial ones
(alternating min/max, bursts, bimodal, one large packet among many small ones, all max).

**Worked example.** Weights 1:2:4:8 and 1000 B packets; score = `(s_i + 1000) / w_i`:

| Packet | t0 | t1 | t2 | t3 | Chosen |
|---|---|---|---|---|---|
| 1 | 1000 | 500 | 250 | **125** | t3 |
| 2 | 1000 | 500 | **250** | 250 | t2 (tie, lower index) |
| 3 | 1000 | 500 | 500 | **250** | t3 |
| 4 | 1000 | 500 | 500 | **375** | t3 |
| 5 | 1000 | **500** | 500 | 500 | t1 (three-way tie) |

After 15 packets the counts are exactly 1/2/4/8, and the same at every multiple of 15
(`EqualSizes_EveryFifteenPacketsSplitOneTwoFourEight`).

**Result (measured, one 20 s run).** Bytes per tunnel were 3391660 / 6783367 / 13567395 /
27135219, a ratio of 1 : 2.0000 : 4.0003 : 8.0006. Every enqueued packet was sent.

**What this does not do.** It matches the *ratios* between targets, not the absolute bitrates.
The input is below the 30 Mbps target sum, so each tunnel gets its share but only about 27–68%
of its kbps target. Meeting absolute targets would mean holding packets, which the spec forbids.

### Step 3: dynamic targets

TBD.

## 3. Concurrency and lifecycle

TBD.

## 4. Correctness and validation

TBD.

## 5. Performance

TBD.

## 6. Limitations

TBD.
