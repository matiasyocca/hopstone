#!/usr/bin/env bash
# Rebuilds third_party/rqs_lib from upstream plus patches/. Run it after
# changing UPSTREAM_COMMIT or a patch.
set -euo pipefail
UPSTREAM_URL=https://github.com/ignotusbucius/open-quickshare.git
UPSTREAM_COMMIT=bb35ca08571252f56d5ad50ad048453976ccd614

root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git -C "$tmp" init -q
git -C "$tmp" fetch -q --depth 1 "$UPSTREAM_URL" "$UPSTREAM_COMMIT"
git -C "$tmp" checkout -q FETCH_HEAD
for patch in "$root"/patches/*.patch; do
    git -C "$tmp" apply "$patch"
done

dest=$root/third_party/rqs_lib
rm -rf "$dest"
mkdir -p "$dest"
cp -r "$tmp"/core_lib/{Cargo.toml,Cargo.lock,build.rs,src,examples} "$dest"/
cp "$tmp/LICENSE" "$dest"/
printf '%s\n%s\n' "$UPSTREAM_URL" "$UPSTREAM_COMMIT" > "$dest/UPSTREAM"
echo "third_party/rqs_lib is at $UPSTREAM_COMMIT plus $(ls "$root"/patches/*.patch | wc -l) patches"
