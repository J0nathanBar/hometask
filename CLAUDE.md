# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

C++17 interview assignment: a concurrent real-time packet scheduler. The infrastructure (packet generators, tunnel manager sink, target bitrate helpers, config, logging) is provided; the task is to implement `IScheduler` strategies in `include/scheduler/` + `src/scheduler/` (currently empty) and wire one into `src/main.cpp` (see the `TODO`, where `PacketGeneratorManager` is constructed with a `nullptr` scheduler). Full requirements live in `docs/tasks_overview.md`; deliverables (including a mandatory `SOLUTION.md` technical walkthrough) in `docs/interview_guidelines.md`.

The three scheduler steps:
1. `round_robin_scheduler` — cycle tunnels 0,1,2,3,…
2. `const_target_bitrate_scheduler` — proportional distribution using `ConstTargetBitrate` (2000/4000/8000/16000 kbps).
3. `dynamic_target_bitrate_scheduler` — uses `RandomTargetBitrate` (1000–10000 kbps), re-queried every 25 ms.

Hard requirements: multiple producer threads call `Enqueue` concurrently; a dispatcher loop sends packets; **`ITunnelManager::SendPacket` must only be called from a single thread**; never hold or drop packets; target ~1500 pkt/s with minimal contention, low latency and low CPU.

## Commands

Dependencies: `build-essential cmake libspdlog-dev libyaml-cpp-dev libgtest-dev clang-format clang-tidy` (GTest is fetched via FetchContent if not installed).

```bash
./scripts/build_and_test_linux.sh            # configure (exports compile_commands.json), build, ctest
cmake -S . -B build && cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
./build/tests/unit-tests --gtest_filter='PacketGeneratorTest.*'   # single test / suite
./build/src/interview-scheduler               # run from repo root: loads configs/default.yaml via relative path
./scripts/lint_linux.sh                       # clang-format --Werror + clang-tidy on *staged* files only
```

Git hooks: `core.hooksPath` is `.githooks`; the pre-commit hook runs lint, build, and the unit tests and blocks the commit on failure.

## Architecture

```
PacketGeneratorManager ─► N × PacketGenerator (one thread each) ─► IScheduler::Enqueue
                                                                     │   ▲
                                                                     │   └─ ITargetBitrateHelper::GetTargetBitrateKbps()
                                                                     ▼
                                                       ITunnelManager::SendPacket(tunnel_id, packet)
```

- `PacketGeneratorManager::Initialize` reads the `packet_generator` list from config and builds one `PacketGenerator` per entry via `GeneratorFactory` (only type `"random"` → `RandomPacketGenerationLogic`, normal-distributed rate/size). Each generator runs its own thread calling `scheduler->Enqueue(shared_ptr<Packet>)` then sleeping `GetNextPacketDelay()`.
- Packet IDs are per-generator counters (`m_next_id` starting at 0), so `Packet::m_id` is **not** globally unique across generators.
- `TunnelManager::SendPacket` is just a trace-log sink.
- `ITargetBitrateHelper::GetTargetBitrateKbps()` returns `std::vector<uint64_t>` (the docs say `vector<int>`; the code is authoritative). `RandomTargetBitrate` keeps an `mt19937_64` seeded once (from `std::random_device`, or an explicit seed for replay); it used to re-seed with 42 on every call (bug B1, fixed with the user's OK).
- Config is accessed through `IConfig` (`YamlConfig`) with variadic path getters, e.g. `config->GetDouble("packet_generator", "0", "var", "rate_mean")`; getters throw on missing keys.
- Logging: `LOG_TRACE/DEBUG/INFO/WARN/ERROR` macros from `common/logger.h` (spdlog). Trace is compiled in; runtime level comes from `logging.level` in config.

## Build layout

- `src/CMakeLists.txt` lists sources explicitly in `CORE_SRC_FILES` → static `core-lib`, linked by both `interview-scheduler` and `unit-tests`. **New `.cpp` files must be added there.**
- `tests/CMakeLists.txt` globs `tests/**/*.cpp` into a single `unit-tests` binary (no edit needed for new tests). Include roots: `include/` and `tests/` (mocks are included as `mocks/mock_*.h`, gmock-based).
- Tests that load config use `tests/configs/default.yaml`, trying several relative paths to work from repo root or build dirs.

## Conventions

Enforced by `.clang-format` / `.clang-tidy`:
- Allman braces, 4-space indent, 100-col limit, left pointer alignment, regrouped/sorted includes.
- Public methods `PascalCase`; private/protected methods and free functions `snake_case`; members `m_snake_case` (including public members, e.g. `Packet::m_id`).
- Interfaces are `I*` classes in an `abstract/` subfolder next to their implementations (`include/<module>/abstract/i_*.h`).

## Rules
- Do not modify provided infrastructure (generators, tunnel manager, target bitrate helpers,
  config, existing tests) unless I explicitly ask. If you find a bug there, report it.
- Never `git commit --no-verify`. If a hook fails, fix the cause.
- Do not make design decisions silently: propose options with tradeoffs and wait for my choice.
  Recorded decisions live in NOTES.md; read it at the start of each session.
- Prefer simple and correct over clever. No lock-free structures unless I ask.
- Every atomic / memory_order needs a one-line comment justifying it.
- Small diffs, one concern per change. Add new .cpp files to CORE_SRC_FILES.
- New schedulers get unit tests using mock ITunnelManager / ITargetBitrateHelper.