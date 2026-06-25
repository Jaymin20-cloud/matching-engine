#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

export PATH="/opt/homebrew/bin:${PATH:-}"

echo "==> Configuring Release build"
cmake --preset release

echo "==> Building Release"
if command -v sysctl >/dev/null 2>&1; then
  cmake --build --preset release -j"$(sysctl -n hw.ncpu)"
else
  cmake --build --preset release -j"$(nproc)"
fi

echo "==> Running tests"
if ctest --test-dir build/release --output-on-failure 2>/dev/null | grep -q "tests passed"; then
  ctest --test-dir build/release --output-on-failure
else
  ./build/release/tests/matching_engine_tests
fi

echo "==> Running benchmarks"
./build/release/benchmarks/matching_engine_benchmarks

echo "==> Running order generator (100k orders)"
./build/release/order_generator --symbol AAPL --num-orders 100000 --rate 100000 --seed 42

echo "==> Done"
