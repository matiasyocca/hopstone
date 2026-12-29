#!/usr/bin/env bash
# Cross-builds the engine for the Cardputer Zero. zig links against glibc 2.36,
# so one binary runs on Debian 12 and 13. Needs protoc, a Rust toolchain and
# `pip install ziglang cargo-zigbuild`.
set -euo pipefail
cd "$(dirname "$0")/../engine"
rustup target add aarch64-unknown-linux-gnu
cargo zigbuild --release --locked --target aarch64-unknown-linux-gnu.2.36 "$@"
echo "$PWD/target/aarch64-unknown-linux-gnu/release/quickshare-engine"
