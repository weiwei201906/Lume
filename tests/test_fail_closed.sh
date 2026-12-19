#!/usr/bin/env bash
# Fail-closed regression tests for the release/build scripts.
#
#   1. build.mcpp: a missing native install tree and an unknown non-empty
#      lume_backend.txt marker must exit nonzero with an actionable message;
#      absent/empty markers still mean OpenGL, the valid markers still select
#      their backend, and Windows' _install-windows selection plus the
#      LUME_INSTALL_DIR override are preserved.
#   2. scripts/package-release.sh: a stale publish archive must be removed
#      before mcpp publish --dry-run; a failing publish, no fresh archive, or
#      more than one fresh archive must exit nonzero without touching the final
#      namespaced release archive; a successful publish must replace it with a
#      verified archive.
#
# Everything runs in a temporary directory with a PATH shim for mcpp, so the
# repository's target/dist and native install trees are never touched.
#
# Usage: tests/test_fail_closed.sh
# Environment: PYTHON (3.11+ with tomllib, else python3/python are probed),
#              CXX (C++23 compiler, else g++/c++/clang++ are probed)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PYTHON_BIN="${PYTHON:-}"
if [[ -n "$PYTHON_BIN" ]] && "$PYTHON_BIN" -c 'import tomllib' >/dev/null 2>&1; then
  :
else
  PYTHON_BIN=""
  for candidate in python3 python; do
    if command -v "$candidate" >/dev/null 2>&1 &&
       "$candidate" -c 'import tomllib' >/dev/null 2>&1; then
      PYTHON_BIN="$candidate"
      break
    fi
  done
fi
if [[ -z "$PYTHON_BIN" ]]; then
  echo "fail-closed tests need Python 3.11+ with tomllib; set PYTHON" >&2
  exit 1
fi
VERSION="$("$PYTHON_BIN" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
if [[ -z "$VERSION" ]]; then
  echo "fail-closed tests could not read the version from mcpp.toml" >&2
  exit 1
fi

CXX_BIN="${CXX:-}"
if [[ -z "$CXX_BIN" ]]; then
  for candidate in g++ c++ clang++; do
    if command -v "$candidate" >/dev/null 2>&1; then
      CXX_BIN="$candidate"
      break
    fi
  done
fi
if [[ -z "$CXX_BIN" ]]; then
  echo "fail-closed tests need a C++23 compiler; set CXX" >&2
  exit 1
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/lume-fail-closed.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

FAILURES=0
check() {
  local name="$1" ok="$2" detail="${3:-}"
  if [[ "$ok" == "1" ]]; then
    echo "PASS $name"
  else
    echo "FAIL $name: $detail"
    FAILURES=$((FAILURES + 1))
  fi
}

# ---------------------------------------------------------------------------
# build.mcpp as a standalone build program
# ---------------------------------------------------------------------------
BUILD_PROGRAM="$WORK/build-mcpp"
case "$(uname -s)" in
  MINGW* | MSYS* | CYGWIN*) BUILD_PROGRAM="$BUILD_PROGRAM.exe" ;;
esac
"$CXX_BIN" -x c++ -std=c++23 -O2 "$ROOT/build.mcpp" -o "$BUILD_PROGRAM"

BUILD_WORK="$WORK/build"
mkdir -p "$BUILD_WORK/project" "$BUILD_WORK/tp-empty" "$BUILD_WORK/missing-install"

make_install() {
  local dir="$1" marker="$2"
  rm -rf "$dir"
  mkdir -p "$dir/lib" "$dir/include"
  if [[ "$marker" != "__absent__" ]]; then
    printf '%b' "$marker" >"$dir/lume_backend.txt"
  fi
}

make_install "$BUILD_WORK/install-opengl" 'opengl\n'
make_install "$BUILD_WORK/install-empty" ''
make_install "$BUILD_WORK/install-nomarker" '__absent__'
make_install "$BUILD_WORK/install-crlf" 'opengl\r\n'
make_install "$BUILD_WORK/install-bogus" 'bogus\n'
make_install "$BUILD_WORK/install-vulkan" 'vulkan\n'
make_install "$BUILD_WORK/install-d3d12" 'd3d12\n'
make_install "$BUILD_WORK/install-metal" 'metal\n'
make_install "$BUILD_WORK/tp-windows/_install" 'opengl\n'
make_install "$BUILD_WORK/tp-windows/_install-windows" 'd3d12\n'
make_install "$BUILD_WORK/tp-linux/_install" 'vulkan\n'

# Runs the build program with a manifest directory outside the repository so
# only the explicit environment selects an install tree. The remaining
# arguments are NAME=VALUE environment entries.
run_build() {
  local name="$1"
  shift
  env -u LUME_THIRDPARTY_DIR -u LUME_INSTALL_DIR MCPP_MANIFEST_DIR="$BUILD_WORK/project" "$@" \
    "$BUILD_PROGRAM" >"$BUILD_WORK/$name.out" 2>"$BUILD_WORK/$name.err"
}

expect_build_pass() {
  local name="$1" out_pattern="$2" absent_pattern="$3"
  shift 3
  local status=0
  run_build "$name" "$@" || status=$?
  local ok=1
  if [[ "$status" -ne 0 ]]; then
    ok=0
    echo "  expected success, got status $status"
    sed 's/^/  err: /' "$BUILD_WORK/$name.err"
  fi
  if [[ -n "$out_pattern" ]] && ! grep -Eq "$out_pattern" "$BUILD_WORK/$name.out"; then
    ok=0
    echo "  stdout missing /$out_pattern/"
  fi
  if [[ -n "$absent_pattern" ]] && grep -Eq "$absent_pattern" "$BUILD_WORK/$name.out"; then
    ok=0
    echo "  stdout unexpectedly matched /$absent_pattern/"
  fi
  check "$name" "$ok"
}

expect_build_fail() {
  local name="$1" err_pattern="$2" absent_pattern="$3"
  shift 3
  local status=0
  run_build "$name" "$@" || status=$?
  local ok=1
  if [[ "$status" -eq 0 ]]; then
    ok=0
    echo "  expected a nonzero exit"
  fi
  if ! grep -Eq "$err_pattern" "$BUILD_WORK/$name.err"; then
    ok=0
    echo "  stderr missing /$err_pattern/"
    sed 's/^/  err: /' "$BUILD_WORK/$name.err"
  fi
  if [[ -n "$absent_pattern" ]] && grep -Eq "$absent_pattern" "$BUILD_WORK/$name.out"; then
    ok=0
    echo "  stdout unexpectedly matched /$absent_pattern/"
  fi
  check "$name" "$ok"
}

expect_build_fail build-missing-tree 'native install tree is missing' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR=
expect_build_fail build-missing-tree-action 'build-thirdparty.sh' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR=
expect_build_fail build-missing-override 'native install tree is missing' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/missing-install"

expect_build_pass build-opengl 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-opengl"
expect_build_pass build-empty-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-empty"
expect_build_pass build-absent-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-nomarker"
expect_build_pass build-crlf-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-crlf"

expect_build_fail build-bogus-marker 'Unknown Lume backend marker .bogus.' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-bogus"
expect_build_fail build-bogus-values 'allowed values are opengl, vulkan, d3d12, and metal' \
  'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-bogus"

expect_build_pass build-vulkan 'mcpp:cfg=LUME_BACKEND_VULKAN' \
  'LUME_BACKEND_OPENGL|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-vulkan"
expect_build_pass build-d3d12 'mcpp:cfg=LUME_BACKEND_D3D12' \
  'LUME_BACKEND_OPENGL|LUME_BACKEND_VULKAN|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-d3d12"
expect_build_pass build-metal 'mcpp:cfg=LUME_BACKEND_METAL' \
  'LUME_BACKEND_OPENGL|LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-metal"
expect_build_pass build-rerun-marker 'mcpp:rerun-if-changed=.*install-vulkan.*lume_backend.txt' '' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/install-vulkan"

expect_build_pass build-override-select 'mcpp:include-dir=.*install-vulkan.*include' \
  'LUME_BACKEND_D3D12' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-windows" LUME_INSTALL_DIR="$BUILD_WORK/install-vulkan"

case "$(uname -s)" in
  MINGW* | MSYS* | CYGWIN*)
    expect_build_pass build-windows-select 'mcpp:include-dir=.*tp-windows.*_install-windows.*include' \
      'LUME_BACKEND_OPENGL' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-windows" LUME_INSTALL_DIR=
    expect_build_pass build-fallback-select 'mcpp:include-dir=.*tp-linux.*_install.*include' \
      'LUME_BACKEND_OPENGL|LUME_BACKEND_D3D12' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-linux" LUME_INSTALL_DIR=
    ;;
  *)
    expect_build_pass build-linux-select 'mcpp:include-dir=.*tp-windows.*_install.*include' \
      'LUME_BACKEND_D3D12' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-windows" LUME_INSTALL_DIR=
    expect_build_pass build-fallback-select 'mcpp:include-dir=.*tp-linux.*_install.*include' \
      'LUME_BACKEND_OPENGL|LUME_BACKEND_D3D12' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-linux" LUME_INSTALL_DIR=
    ;;
esac

# ---------------------------------------------------------------------------
# package-release.sh against temporary repositories and a fake mcpp
# ---------------------------------------------------------------------------
PKG_WORK="$WORK/pkg"
mkdir -p "$PKG_WORK/bin" "$PKG_WORK/pkg-src/lume-$VERSION"
printf 'README\n' >"$PKG_WORK/pkg-src/lume-$VERSION/README.md"
tar -czf "$PKG_WORK/fake-source.tar.gz" -C "$PKG_WORK/pkg-src" "lume-$VERSION"

cat >"$PKG_WORK/bin/mcpp" <<'SHIM'
#!/usr/bin/env bash
set -uo pipefail
echo "fake mcpp: $*"
if [[ "${1:-}" != "publish" || "${2:-}" != "--dry-run" ]]; then
  echo "fake mcpp: unexpected invocation" >&2
  exit 90
fi
case "${FAKE_MCPP_MODE:-fail}" in
  fail)
    echo "simulated publish failure" >&2
    exit 1
    ;;
  none)
    exit 0
    ;;
  two)
    mkdir -p target/dist
    cp "$FAKE_TARBALL" "target/dist/lume-$FAKE_VERSION.tar.gz"
    cp "$FAKE_TARBALL" "target/dist/other.lume-$FAKE_VERSION.tar.gz"
    exit 0
    ;;
  unexpected)
    mkdir -p target/dist
    cp "$FAKE_TARBALL" "target/dist/other.lume-$FAKE_VERSION.tar.gz"
    exit 0
    ;;
  ok)
    # The script must have removed the stale publish archive, while the final
    # namespaced release archive from the previous run must still be present.
    if [[ -e "target/dist/lume-$FAKE_VERSION.tar.gz" ]]; then
      echo "fake mcpp: stale publish archive was not removed before publish" >&2
      exit 42
    fi
    if [[ ! -f "target/dist/weiwei201906.lume-$FAKE_VERSION.tar.gz" ]] ||
       ! grep -q FINAL_SENTINEL "target/dist/weiwei201906.lume-$FAKE_VERSION.tar.gz"; then
      echo "fake mcpp: final namespaced archive was deleted or modified before publish" >&2
      exit 43
    fi
    mkdir -p target/dist
    cp "$FAKE_TARBALL" "target/dist/lume-$FAKE_VERSION.tar.gz"
    exit 0
    ;;
  *)
    echo "fake mcpp: unknown mode ${FAKE_MCPP_MODE}" >&2
    exit 91
    ;;
esac
SHIM
chmod +x "$PKG_WORK/bin/mcpp"

make_repo() {
  local dir="$1"
  rm -rf "$dir"
  mkdir -p "$dir/scripts" "$dir/thirdparty/taitank/src" "$dir/thirdparty/_install/lib" \
    "$dir/thirdparty/_install/include" "$dir/target/dist"
  cp "$ROOT/scripts/package-release.sh" "$dir/scripts/"
  cp "$ROOT/mcpp.toml" "$dir/"
  printf 'fake tgfx\n' >"$dir/thirdparty/_install/lib/tgfx.a"
  printf 'fake x11\n' >"$dir/thirdparty/_install/lib/libX11.so"
  printf '// fake taitank\n' >"$dir/thirdparty/taitank/src/taitank.h"
  printf 'stale publish archive\n' >"$dir/target/dist/lume-$VERSION.tar.gz"
  printf 'FINAL_SENTINEL\n' >"$dir/target/dist/weiwei201906.lume-$VERSION.tar.gz"
}

# Runs package-release.sh for one repository in one shim mode; leaves the exit
# status in PKG_STATUS and the output in $repo/out.log and $repo/err.log.
run_package() {
  local repo="$1" mode="$2"
  PKG_STATUS=0
  env PATH="$PKG_WORK/bin:$PATH" PYTHON="$PYTHON_BIN" FAKE_MCPP_MODE="$mode" \
    FAKE_VERSION="$VERSION" FAKE_TARBALL="$PKG_WORK/fake-source.tar.gz" \
    bash "$repo/scripts/package-release.sh" >"$repo/out.log" 2>"$repo/err.log" ||
    PKG_STATUS=$?
}

expect_package_failure() {
  local name="$1" repo="$2" mode="$3" err_pattern="$4"
  run_package "$repo" "$mode"
  local ok=1
  if [[ "$PKG_STATUS" -eq 0 ]]; then
    ok=0
    echo "  expected a nonzero exit"
  fi
  if ! grep -Eq "$err_pattern" "$repo/err.log"; then
    ok=0
    echo "  stderr missing /$err_pattern/"
    sed 's/^/  err: /' "$repo/err.log"
  fi
  if ! grep -q FINAL_SENTINEL "$repo/target/dist/weiwei201906.lume-$VERSION.tar.gz"; then
    ok=0
    echo "  final namespaced archive was replaced"
  fi
  # The 'two' shim deliberately leaves its extra publish outputs behind.
  if [[ "$mode" != "two" && -e "$repo/target/dist/lume-$VERSION.tar.gz" ]]; then
    ok=0
    echo "  stale publish archive is still present"
  fi
  check "$name" "$ok"
}

REPO="$PKG_WORK/fail"
make_repo "$REPO"
expect_package_failure package-publish-failure "$REPO" fail 'publish --dry-run failed'

REPO="$PKG_WORK/none"
make_repo "$REPO"
expect_package_failure package-no-fresh-archive "$REPO" none 'must produce exactly one fresh'
grep -q 'found 0' "$REPO/err.log" || {
  echo "FAIL package-no-fresh-archive: expected 'found 0'"
  FAILURES=$((FAILURES + 1))
}

REPO="$PKG_WORK/two"
make_repo "$REPO"
expect_package_failure package-two-fresh-archives "$REPO" two 'must produce exactly one fresh'
grep -q 'found 2' "$REPO/err.log" || {
  echo "FAIL package-two-fresh-archives: expected 'found 2'"
  FAILURES=$((FAILURES + 1))
}

REPO="$PKG_WORK/unexpected"
make_repo "$REPO"
expect_package_failure package-unexpected-archive "$REPO" unexpected 'unexpected archive'

REPO="$PKG_WORK/ok"
make_repo "$REPO"
run_package "$REPO" ok
ok=1
if [[ "$PKG_STATUS" -ne 0 ]]; then
  ok=0
  echo "  expected success, got status $PKG_STATUS"
  sed 's/^/  err: /' "$REPO/err.log"
fi
if ! grep -q "wrote .*weiwei201906.lume-$VERSION.tar.gz" "$REPO/out.log"; then
  ok=0
  echo "  missing 'wrote' line"
fi
if [[ -e "$REPO/target/dist/lume-$VERSION.tar.gz" ]]; then
  ok=0
  echo "  publish archive was not cleaned up"
fi
FINAL_ARCHIVE="$REPO/target/dist/weiwei201906.lume-$VERSION.tar.gz"
if [[ ! -f "$FINAL_ARCHIVE" ]]; then
  ok=0
  echo "  final namespaced archive is missing"
elif grep -q FINAL_SENTINEL "$FINAL_ARCHIVE"; then
  ok=0
  echo "  final namespaced archive still has the old sentinel"
else
  LISTING="$(tar -tzf "$FINAL_ARCHIVE")"
  if ! grep -q "lume-$VERSION/thirdparty/_install/lib/tgfx.a" <<<"$LISTING"; then
    ok=0
    echo "  archive is missing its Linux tgfx payload"
  fi
  if ! grep -q "lume-$VERSION/taitank-src/taitank.h" <<<"$LISTING"; then
    ok=0
    echo "  archive is missing its Taitank payload"
  fi
fi
check package-success-replaces-final "$ok"

if [[ "$FAILURES" -ne 0 ]]; then
  echo "fail-closed tests: $FAILURES failure(s)"
  exit 1
fi
echo "fail-closed tests: ok"
