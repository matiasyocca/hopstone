#!/usr/bin/env bash
# Builds dist/hopstone_*_arm64.deb: the engine, then the UI around it.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts/build-engine-arm64.sh
cmake --preset cp0-cross \
    -DQUICKSHARE_ENGINE_BINARY="$PWD/engine/target/aarch64-unknown-linux-gnu/release/quickshare-engine"
cmake --build --preset cp0-cross-rel
cpack --preset cp0-cross-deb
ls -l dist/*.deb
