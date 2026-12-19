#!/usr/bin/env bash
# Local preflight for Lume contributors. Thin wrapper around the scripts CI
# runs; see CONTRIBUTING.md for prerequisites.
#
# Usage:
#   scripts/check.sh --fast      version metadata, ASCII, formatting
#   scripts/check.sh --tidy      generated gflags/glog headers, then clang-tidy
#   scripts/check.sh --package   clean-tree package/consumer check
#   scripts/check.sh --all       fast, build, test, bench, tidy, then package
#   scripts/check.sh --sandbox   published-package sandbox check (post-merge)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

usage() {
  sed -n '3,10p' "$0" | sed 's/^# \{0,1\}//'
}

ensure_headers() {
  if ! command -v cmake >/dev/null 2>&1; then
    echo "check.sh: cmake is required for the tidy headers" >&2
    exit 1
  fi
  if [[ ! -f thirdparty/_build/gflags/include/gflags/gflags.h ]]; then
    cmake -S thirdparty/gflags -B thirdparty/_build/gflags \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
      -DBUILD_TESTING=OFF \
      -DINSTALL_HEADERS=ON \
      -DBUILD_SHARED_LIBS=OFF \
      -DBUILD_STATIC_LIBS=ON
  fi
  if [[ ! -f thirdparty/_build/glog/glog/export.h ]]; then
    cmake -S thirdparty/glog -B thirdparty/_build/glog \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
      -DBUILD_TESTING=OFF \
      -DWITH_GFLAGS=OFF \
      -DWITH_UNWIND=OFF
  fi
}

fast() {
  ./scripts/check-version.sh
  ./scripts/check-ascii.sh
  ./scripts/format.sh --check
}

tidy() {
  if [[ ! -f thirdparty/_install/include/tgfx/core/Canvas.h &&
        ! -f thirdparty/tgfx/include/tgfx/core/Canvas.h ]]; then
    echo "check.sh: native headers are missing; run scripts/bootstrap.sh and" >&2
    echo "scripts/build-thirdparty.sh first" >&2
    exit 1
  fi
  ensure_headers
  ./scripts/tidy.sh
}

case "${1:---fast}" in
  --fast | -f)
    fast
    ;;
  --tidy | -t)
    tidy
    ;;
  --package | -p)
    ./scripts/check-package.sh
    ;;
  --sandbox | -s)
    ./scripts/check-sandbox.sh
    ;;
  --all | -a)
    fast
    ./scripts/build.sh
    ./scripts/test.sh
    ./scripts/bench.sh
    tidy
    ./scripts/check-package.sh
    ;;
  --help | -h)
    usage
    ;;
  *)
    echo "check.sh: unknown option '$1'" >&2
    usage >&2
    exit 2
    ;;
esac
