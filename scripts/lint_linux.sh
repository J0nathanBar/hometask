#!/usr/bin/env bash
set -euo pipefail

repo_root="$(git rev-parse --show-toplevel)"
cd "$repo_root"

# Collect staged C/C++ files
mapfile -t files < <(git diff --cached --name-only --diff-filter=ACMR | grep -E "\.(h|hpp|hh|c|cc|cpp|cxx)$" || true)

if (( ${#files[@]} )); then
  echo "Running clang-format check on staged files..."
  for f in "${files[@]}"; do
    clang-format --dry-run --Werror "$f"
  done
  echo "Running clang-tidy on staged files..."
  # Ensure compile_commands.json exists
  if [[ ! -f build/compile_commands.json ]]; then
    cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null
  fi
  # Run clang-tidy (limit warnings to our include/src trees)
  for f in "${files[@]}"; do
    if [[ -f "$f" ]]; then
      clang-tidy -p build -header-filter="^$(pwd)/include/.*" "$f" || { echo "clang-tidy failed on $f"; exit 1; }
    fi
  done
else
  echo "No staged C/C++ files to lint."
fi
