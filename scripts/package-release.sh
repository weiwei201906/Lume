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

DIST_DIR="$ROOT/target/dist"
FINAL_ARCHIVE="$DIST_DIR/weiwei201906.lume-${VERSION}.tar.gz"
PUBLISH_ARCHIVE="$DIST_DIR/lume-${VERSION}.tar.gz"
mkdir -p "$DIST_DIR"

# Remove stale archives before publishing so a failed or partial publish can
# never be satisfied by an earlier run's output. The namespaced release archive
# is this script's final output, not publish input, so keep it until a verified
# replacement is moved into place.
shopt -s nullglob
STALE=("$DIST_DIR"/*"lume-${VERSION}.tar.gz")
shopt -u nullglob
if (( ${#STALE[@]} > 0 )); then
  for archive in "${STALE[@]}"; do
    if [[ "$archive" != "$FINAL_ARCHIVE" ]]; then
      rm -f "$archive"
    fi
  done
fi

if ! ./scripts/make-source-archive.sh; then
  echo "source archive creation failed; refusing to repack" >&2
  exit 1
fi

# Require exactly one fresh archive from this publish run. The namespaced final
# archive is excluded: a previous release with the same version is not fresh.
FRESH=()
shopt -s nullglob
for archive in "$DIST_DIR"/*"lume-${VERSION}.tar.gz"; do
  if [[ "$archive" != "$FINAL_ARCHIVE" ]]; then
    FRESH+=("$archive")
  fi
done
shopt -u nullglob
if (( ${#FRESH[@]} != 1 )); then
  echo "source archive step must produce exactly one fresh *lume-${VERSION}.tar.gz; found ${#FRESH[@]}" >&2
  if (( ${#FRESH[@]} > 0 )); then
    printf '  %s\n' "${FRESH[@]}" >&2
  fi
  exit 1
fi
SOURCE="${FRESH[0]}"
if [[ "$SOURCE" != "$PUBLISH_ARCHIVE" ]]; then
  echo "source archive step produced unexpected archive $SOURCE (expected $PUBLISH_ARCHIVE)" >&2
  exit 1
fi
if [[ ! -s "$SOURCE" ]]; then
  echo "source archive step produced an empty archive: $SOURCE" >&2
  exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
tar -xzf "$SOURCE" -C "$TMP"
PACKAGE_ROOT="$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
if [[ -z "$PACKAGE_ROOT" || ! -d "$PACKAGE_ROOT" ]]; then
  echo "publish archive does not contain a top-level package directory" >&2
  exit 1
fi
mkdir -p "$PACKAGE_ROOT/thirdparty"
cp -a thirdparty/_install "$PACKAGE_ROOT/thirdparty/_install"
if [[ -d thirdparty/_install-windows ]]; then
  # A release built from the combined payload carries the Windows native tree
  # beside the Linux one; build.mcpp selects _install-windows on Windows.
  cp -a thirdparty/_install-windows "$PACKAGE_ROOT/thirdparty/_install-windows"
fi
# git archive records the taitank submodule as an empty directory. Remove that
# placeholder first so cp does not nest the subtree as thirdparty/taitank/taitank.
rm -rf "$PACKAGE_ROOT/thirdparty/taitank"
mkdir -p "$PACKAGE_ROOT/thirdparty"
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

# Build the release archive in the temporary directory and move it over the
# final namespaced output only after every payload check above has passed.
STAGED="$TMP/weiwei201906.lume-${VERSION}.tar.gz"
tar -czf "$STAGED" -C "$TMP" "$(basename "$PACKAGE_ROOT")"
mv -f "$STAGED" "$FINAL_ARCHIVE"
rm -f "$SOURCE"
echo "wrote $FINAL_ARCHIVE"
