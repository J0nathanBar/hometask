# Interview Scheduler Project

A C++17 implementation of a concurrent real-time packet scheduler for interview candidates.

## Tasks Overview

- Step 1: Round Robin Scheduler — distribute packets across tunnels 0,1,2,3 in order.
- Step 2: Scheduler for Const Target Bitrate — proportionally distribute based on fixed per-tunnel targets.
- Step 3: Scheduler for Random Target Bitrate — adapt to changing targets (query every 25 ms).
- Step 4: Technical Walkthrough (mandatory) — document and defend your engineering decisions in `SOLUTION.md`.

## 📚 Documentation

1. **[Interview Guidelines](docs/interview_guidelines.md)** - Rules, deliverables, and submission requirements  
2. **[Project Explanation](docs/project_explanation.md)** - Architecture overview and data flow
3. **[Tasks overview](docs/tasks_overview.md)** - 3-step implementation approach and requirements
4. **[Build and Run Guide (Linux)](docs/build_and_run_linux.md)** - Linux setup, build, testing, and running instructions