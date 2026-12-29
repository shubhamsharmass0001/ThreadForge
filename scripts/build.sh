#!/usr/bin/env bash
set -euo pipefail

MODE="${1:-Release}"
BUILD_DIR="build-${MODE,,}"
SAN_FLAGS=()

case "$MODE" in
  Debug|Release|RelWithDebInfo)
    BUILD_TYPE="$MODE"
    ;;
  asan)
    BUILD_TYPE="RelWithDebInfo"
    SAN_FLAGS=(-DTHREADFORGE_ENABLE_ASAN=ON -DTHREADFORGE_ENABLE_UBSAN=ON)
    ;;
  tsan)
    BUILD_TYPE="RelWithDebInfo"
    SAN_FLAGS=(-DTHREADFORGE_ENABLE_TSAN=ON)
    ;;
  *)
    echo "Usage: $0 [Release|Debug|RelWithDebInfo|asan|tsan]" >&2
    exit 1
    ;;
esac

cmake -B "$BUILD_DIR" -G Ninja \
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
  -DTHREADFORGE_BUILD_TESTS=ON \
  -DTHREADFORGE_BUILD_EXAMPLES=ON \
  -DTHREADFORGE_BUILD_BENCHMARKS=ON \
  "${SAN_FLAGS[@]}"

cmake --build "$BUILD_DIR" --parallel
ctest --test-dir "$BUILD_DIR" --output-on-failure
