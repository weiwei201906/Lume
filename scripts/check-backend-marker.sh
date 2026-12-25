#!/usr/bin/env bash
# Validate a native payload's lume_backend.txt.
#
# Usage: scripts/check-backend-marker.sh <install-dir|marker-file> <platform> <backend>
#
# Current marker format (written by thirdparty/CMakeLists.txt):
#   platform=windows
#   backend=d3d12
# A legacy single-line backend name (for example `opengl`) is accepted for
# older archives. Platform is checked for keyed markers and must match the
# caller's expected platform (`linux`, `windows`, or `macos`).
set -euo pipefail

if (( $# != 3 )); then
  echo "usage: $0 <install-dir|marker-file> <platform> <backend>" >&2
  exit 2
fi

TARGET="$1"
EXPECTED_PLATFORM="$2"
EXPECTED_BACKEND="$3"
if [[ -d "$TARGET" ]]; then
  TARGET="${TARGET}/lume_backend.txt"
fi
if [[ ! -f "$TARGET" ]]; then
  echo "missing backend marker: ${TARGET}" >&2
  exit 1
fi

platform=""
backend=""
count=0
legacy=0
while IFS= read -r raw || [[ -n "$raw" ]]; do
  line="${raw%$'\r'}"
  line="${line#"${line%%[![:space:]]*}"}"
  line="${line%"${line##*[![:space:]]}"}"
  [[ -z "$line" ]] && continue
  count=$((count + 1))
  if [[ "$line" != *=* ]]; then
    if (( count != 1 )) || [[ "$legacy" == "1" || -n "$backend" || -n "$platform" ]]; then
      echo "malformed backend marker '${line}' in ${TARGET}" >&2
      exit 1
    fi
    legacy=1
    backend="$line"
    continue
  fi
  key="${line%%=*}"
  value="${line#*=}"
  case "$key" in
    platform)
      if [[ -n "$platform" ]]; then
        echo "duplicate platform= line in ${TARGET}" >&2
        exit 1
      fi
      platform="$value"
      ;;
    backend)
      if [[ -n "$backend" ]]; then
        echo "duplicate backend= line in ${TARGET}" >&2
        exit 1
      fi
      backend="$value"
      ;;
    *)
      echo "unknown marker key '${key}' in ${TARGET}" >&2
      exit 1
      ;;
  esac
done < "$TARGET"

if (( count == 0 )); then
  echo "empty backend marker: ${TARGET}" >&2
  exit 1
fi
if [[ -z "$backend" ]]; then
  echo "backend marker has no backend: ${TARGET}" >&2
  exit 1
fi
if (( legacy == 0 )) && [[ -z "$platform" ]]; then
  echo "keyed backend marker needs platform= and backend=: ${TARGET}" >&2
  exit 1
fi
if [[ -n "$platform" && "$platform" != "$EXPECTED_PLATFORM" ]]; then
  echo "marker platform '${platform}' does not match expected '${EXPECTED_PLATFORM}': ${TARGET}" >&2
  exit 1
fi
if [[ "$backend" != "$EXPECTED_BACKEND" ]]; then
  echo "marker backend '${backend}' does not match expected '${EXPECTED_BACKEND}': ${TARGET}" >&2
  exit 1
fi
if (( legacy == 1 )); then
  echo "legacy-backend=${backend}"
else
  echo "platform=${platform};backend=${backend}"
fi
