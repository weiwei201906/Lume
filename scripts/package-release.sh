#!/usr/bin/env bash
# Build the source package and add the native Linux install tree so a clean
# consumer can build Lume without a separate thirdparty bootstrap.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

VERSION="$("${PYTHON:-python3}" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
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
if [[ -d thirdparty/_install-windows ]]; then
  # A release built from the combined payload carries the Windows native tree
  # beside the Linux one; build.mcpp selects _install-windows on Windows.
  cp -a thirdparty/_install-windows "$PACKAGE_ROOT/thirdparty/_install-windows"
fi
cp -a thirdparty/taitank "$PACKAGE_ROOT/thirdparty/taitank"
cp -a thirdparty/taitank/src "$PACKAGE_ROOT/taitank-src"
rm -rf "$PACKAGE_ROOT/thirdparty/taitank/.git"

# A clean Linux consumer needs the X11/EGL/GLES development files too. Copy
# them into the embedded install tree so no system -dev packages are required.
if [[ "$(uname -s)" == "Linux" ]]; then
  for include in X11 GL EGL GLES2 GLES3 KHR; do
    if [[ -d "/usr/include/${include}" ]]; then
      cp -a "/usr/include/${include}" "$PACKAGE_ROOT/thirdparty/_install/include/"
    fi
  done
  for libdir in /usr/lib/x86_64-linux-gnu /usr/lib/aarch64-linux-gnu /usr/lib64 /usr/lib; do
    if [[ ! -d "$libdir" ]]; then
      continue
    fi
    for pattern in 'libX11.so*' 'libXext.so*' 'libEGL.so*' 'libGLESv2.so*' 'libGL.so*' \
                   'libcrypto.so*'; do
      for library in "$libdir"/$pattern; do
        if [[ -e "$library" ]]; then
          cp -a "$library" "$PACKAGE_ROOT/thirdparty/_install/lib/"
        fi
      done
    done
  done
fi

if [[ ! -f "$PACKAGE_ROOT/thirdparty/_install/lib/tgfx.a" ||
      ! -f "$PACKAGE_ROOT/taitank-src/taitank.h" ]]; then
  echo "repacked archive is missing its native payload" >&2
  exit 1
fi
if [[ "$(uname -s)" == "Linux" ]] &&
   [[ ! -f "$PACKAGE_ROOT/thirdparty/_install/lib/libX11.so" ]]; then
  echo "repacked archive is missing the Linux X11 development payload" >&2
  exit 1
fi
if [[ -d thirdparty/_install-windows ]] &&
   [[ ! -f "$PACKAGE_ROOT/thirdparty/_install-windows/lib/tgfx.a" ]]; then
  echo "repacked archive is missing the Windows native payload" >&2
  exit 1
fi

OUT="target/dist/weiwei201906.lume-${VERSION}.tar.gz"
tar -czf "$OUT" -C "$TMP" "$(basename "$PACKAGE_ROOT")"
rm -f "$SOURCE"
echo "wrote $OUT"
