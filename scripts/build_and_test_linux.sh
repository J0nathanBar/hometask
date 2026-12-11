#!/usr/bin/env bash
set -euo pipefail

repo_root="$(git rev-parse --show-toplevel)"
cd "$repo_root"

echo "Configuring (export compile_commands.json)..."
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null
echo "Building..."
cmake --build build -j >/dev/null

# Check for unit-tests binary in the correct location
if [[ -f build/tests/unit-tests ]]; then
  echo "Running tests..."
  ctest --test-dir build --output-on-failure --verbose
elif [[ -f build/unit-tests ]]; then
  echo "Running tests..."
  ctest --test-dir build --output-on-failure --verbose
else
  echo "No unit-tests target present; skipping tests."
fi
