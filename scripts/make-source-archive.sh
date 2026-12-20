#!/usr/bin/env bash
# Create the source archive for a Lume release from the committed HEAD.
#
# mcpp publish --dry-run used to produce this archive, but mcpp 2026.12.18.1's
# publish pipeline fails on this host and on CI with "sha256: failed to hash
# tarball" and changed the archive naming. The archive contract is just git
# archive of HEAD with a top-level directory, so make it deterministically here;
# descriptor generation and xpkg parsing still use mcpp.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

VERSION="$("${PYTHON:-python3}" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
DIST_DIR="$ROOT/target/dist"
OUT="$DIST_DIR/lume-${VERSION}.tar.gz"
mkdir -p "$DIST_DIR"
rm -f "$OUT"
git archive --format=tar.gz --prefix="weiwei201906.lume-${VERSION}/" -o "$OUT" HEAD
if [[ ! -s "$OUT" ]]; then
  echo "source archive was not created: $OUT" >&2
  exit 1
fi
echo "wrote $OUT"
