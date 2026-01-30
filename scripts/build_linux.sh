#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

git pull --rebase 2>/dev/null || true

BUILD_DIR="${ROOT_DIR}/build_linux"
TARGET="${1:-all}"

cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Debug

if [[ "$TARGET" == "all" ]]; then
  cmake --build "$BUILD_DIR" -- -j
elif [[ "$TARGET" == "lab1" ]]; then
  cmake --build "$BUILD_DIR" --target lab1_hello -- -j
elif [[ "$TARGET" == "lab2" ]]; then
  cmake --build "$BUILD_DIR" --target lab2_process_runner_test -- -j
else
  echo "Unknown target: $TARGET (use: all | lab1 | lab2)" >&2
  exit 2
fi

echo "Binaries: $BUILD_DIR/bin"
