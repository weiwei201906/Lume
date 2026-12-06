#!/usr/bin/env bash
# Build the source package and add the native Linux install tree so a clean
# consumer can build Lume without a separate thirdparty bootstrap.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

VERSION="$(python3 -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
if [[ ! -d thirdparty/_install/lib || ! -d thirdparty/taitank/src ]]; then
  echo "native install tree is missing; run scripts/build-thirdparty.sh first" >&2
  exit 1
fi

mkdir -p target/dist

set +e
mcpp publish --dry-run > target/dist/publish.log 2>&1
status=$?
set -e
cat target/dist/publish.log
SOURCE="$(ls target/dist/*lume-${VERSION}.tar.gz 2>/dev/null | head -n 1 || true)"
if [[ -z "$SOURCE" ]]; then
  echo "mcpp publish produced no lume-${VERSION}.tar.gz (status $status)" >&2
  exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
tar -xzf "$SOURCE" -C "$TMP"
PACKAGE_ROOT="$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
mkdir -p "$PACKAGE_ROOT/thirdparty"
cp -a thirdparty/_install "$PACKAGE_ROOT/thirdparty/_install"
cp -a thirdparty/taitank "$PACKAGE_ROOT/thirdparty/taitank"
cp -a thirdparty/taitank/src "$PACKAGE_ROOT/taitank-src"
rm -rf "$PACKAGE_ROOT/thirdparty/taitank/.git"
if [[ ! -f "$PACKAGE_ROOT/thirdparty/_install/lib/tgfx.a" ||
      ! -f "$PACKAGE_ROOT/taitank-src/taitank.h" ]]; then
  echo "repacked archive is missing its native payload" >&2
  exit 1
fi

OUT="target/dist/weiwei201906.lume-${VERSION}.tar.gz"
tar -czf "$OUT" -C "$TMP" "$(basename "$PACKAGE_ROOT")"
rm -f "$SOURCE"
echo "wrote $OUT"
