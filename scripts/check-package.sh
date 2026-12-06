#!/usr/bin/env bash
# Reproduce the parts of mcpp-index CI that can run inside the Lume repository:
# Form A descriptor generation, xpkg parsing, platform parity, and a downstream
# consumer build against the package.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PYTHON="${PYTHON:-python3}"
cd "$ROOT"

if [[ -n "$(git status --porcelain)" ]]; then
  echo "package check needs a clean working tree" >&2
  git status --short >&2
  exit 1
fi

VERSION="$("$PYTHON" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
PACKAGE="$("$PYTHON" -c 'import tomllib; p=tomllib.load(open("mcpp.toml", "rb"))["package"]; print(p["namespace"] + "." + p["name"])')"
INSTALL_DIR="${LUME_INSTALL_DIR:-$ROOT/thirdparty/_install}"
THIRDPARTY_DIR="${LUME_THIRDPARTY_DIR:-$ROOT/thirdparty}"

if [[ ! -f "$INSTALL_DIR/lib/tgfx.a" ]]; then
  TGFX_LIB="$(find "$INSTALL_DIR" -name 'tgfx.a' -print -quit 2>/dev/null || true)"
  if [[ -z "$TGFX_LIB" ]]; then
    echo "native install tree is missing tgfx.a under: $INSTALL_DIR" >&2
    exit 1
  fi
fi

TMP="${TMPDIR:-$ROOT/target}/lume-package-check"
rm -rf "$TMP"
mkdir -p "$TMP"
trap 'rm -rf "$TMP"' EXIT

echo "== package: publish dry run =="
set +e
mcpp publish --dry-run >"$TMP/publish.log" 2>&1
publish_status=$?
set -e
cat "$TMP/publish.log"
TARBALL="$ROOT/target/dist/${PACKAGE}-${VERSION}.tar.gz"
if [[ ! -f "$TARBALL" ]]; then
  echo "mcpp publish produced no tarball (status $publish_status)" >&2
  exit 1
fi

echo "== package: Form A descriptor =="
"$PYTHON" "$ROOT/scripts/emit-xpkg.py" \
  --manifest "$ROOT/mcpp.toml" \
  --tarball "$TARBALL" \
  --output "$TMP/weiwei201906.lume.lua"
mcpp xpkg parse --all-os "$TMP/weiwei201906.lume.lua"

echo "== package: downstream consumer =="
CONSUMER="$TMP/consumer"
DEP_PATH="$ROOT"
if command -v cygpath >/dev/null 2>&1; then
  DEP_PATH="$(cygpath -m "$ROOT")"
fi
mkdir -p "$CONSUMER/src"
cat >"$CONSUMER/mcpp.toml" <<EOF
[package]
name = "lume-package-consumer"
version = "0.0.0"
standard = "c++23"

[dependencies]
weiwei201906.lume = { path = "$DEP_PATH" }
EOF
cat >"$CONSUMER/src/main.cpp" <<'EOF'
import std;
import lume;

auto main() -> int {
  auto root = std::make_shared<lume::Column>();
  root->SetWidth(320.0F);
  root->SetHeight(200.0F);
  auto label = std::make_shared<lume::Text>("Lume", 24.0F);
  root->AddChild(label);
  root->Layout(320.0F, 200.0F);
  return label->Bounds().Width() > 0.0F ? 0 : 1;
}
EOF

LUME_THIRDPARTY_DIR="$THIRDPARTY_DIR" \
LUME_INSTALL_DIR="$INSTALL_DIR" \
  bash -c 'cd "$1" && mcpp build' _ "$CONSUMER"

echo "package check: ok"
