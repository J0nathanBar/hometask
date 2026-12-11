# Build and Run Guide (Linux)

## Prerequisites
- Linux with GCC 10+ (g++) or Clang 10+
- CMake 3.16+
- Install dependencies: `sudo apt update && sudo apt install -y build-essential cmake libspdlog-dev libyaml-cpp-dev libgtest-dev clang-format clang-tidy`

## Quick Start
```bash
# Build and test
./scripts/build_and_test_linux.sh

# Or manually:
cmake -S . -B build
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

## Run
```bash
./build/interview-scheduler
```

## Run Tests
```bash
ctest --test-dir build --output-on-failure
```

## Scripts
- `./scripts/build_and_test_linux.sh` - Build and test (Linux)
- `./scripts/lint_linux.sh` - Code formatting and analysis (Linux)

## Notes
- C++17 standard
- Uses spdlog, yaml-cpp, GoogleTest, and threading libraries
- All scripts run from project root
- Linux-specific build and test scripts 