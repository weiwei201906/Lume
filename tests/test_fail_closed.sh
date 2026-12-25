#!/usr/bin/env bash
# Fail-closed regression tests for the release/build scripts.
#
#   1. build.mcpp: a missing native install tree and malformed or mismatched
#      lume_backend.txt markers must exit nonzero with an actionable message.
#      The keyed format is two lines (`platform=<os>`, `backend=<backend>`):
#      platform must equal mcpp::target_os(), the backend must be supported on
#      that platform and select the matching bridge source and link set.
#      Legacy single-line backend markers and absent/empty markers still work;
#      Windows' _install-windows selection and the LUME_INSTALL_DIR override
#      are preserved. Windows link libraries are asserted per backend: only
#      D3D12 links d3d12/dcomp/d3dcompiler/dxgi, only OpenGL links opengl32,
#      and Vulkan links neither.
#   2. scripts/package-release.sh: a stale publish archive must be removed
#      before the source-archive step; a failing archive step, no fresh
#      archive, an unexpected archive, or more than one fresh archive must exit
#      nonzero without touching the final namespaced release archive; a
#      successful archive step must replace it with a verified archive.
#
# Everything runs in a temporary directory with build-program/archive shims, so
# the repository's target/dist and native install trees are never touched. The
# build-program section uses a freshly built target/.build-mcpp/build.mcpp.exe
# when available (mcpp build or mcpp build --configure-only writes it), because
# build.mcpp imports std/mcpp/mcpplibs.os and needs mcpp's module mapper.
#
# Usage: tests/test_fail_closed.sh
# Environment: PYTHON (3.11+ with tomllib, else python3/python are probed),
#              LUME_BUILD_PROGRAM (explicit build-program binary), or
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/lume-fail-closed.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

HOST_OS=""
case "$(uname -s)" in
  MINGW* | MSYS* | CYGWIN*) HOST_OS="windows" ;;
  Darwin*) HOST_OS="macos" ;;
  *) HOST_OS="linux" ;;
esac
OTHER_OS="linux"
if [[ "$HOST_OS" == "linux" ]]; then
  OTHER_OS="windows"
fi

# The build program imports std, mcpp and mcpplibs.os, so a plain compiler
# invocation needs mcpp's module mapper. Prefer a freshly built build program
# (mcpp build / mcpp build --configure-only writes target/.build-mcpp/build.mcpp.exe),
# or an explicit LUME_BUILD_PROGRAM. Only fall back to compiling build.mcpp with
# CXX when no fresh cached program exists.
BUILD_PROGRAM=""
CACHED_BUILD_PROGRAM="$ROOT/target/.build-mcpp/build.mcpp.exe"
if [[ ! -x "$CACHED_BUILD_PROGRAM" ]]; then
  CACHED_BUILD_PROGRAM="$ROOT/target/.build-mcpp/build.mcpp"
fi
if [[ -n "${LUME_BUILD_PROGRAM:-}" ]]; then
  if [[ ! -x "$LUME_BUILD_PROGRAM" ]]; then
    echo "fail-closed tests: LUME_BUILD_PROGRAM is not executable: $LUME_BUILD_PROGRAM" >&2
    exit 1
  fi
  BUILD_PROGRAM="$LUME_BUILD_PROGRAM"
elif [[ -x "$CACHED_BUILD_PROGRAM" ]] && ! [[ "$ROOT/build.mcpp" -nt "$CACHED_BUILD_PROGRAM" ]]; then
  BUILD_PROGRAM="$CACHED_BUILD_PROGRAM"
else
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
    echo "fail-closed tests need a fresh build program: run 'mcpp build --configure-only' (or 'mcpp build') and rerun, or set LUME_BUILD_PROGRAM" >&2
    exit 1
  fi
  BUILD_PROGRAM="$WORK/build-mcpp"
  if [[ "$HOST_OS" == "windows" ]]; then
    BUILD_PROGRAM="$BUILD_PROGRAM.exe"
  fi
  if ! "$CXX_BIN" -x c++ -std=c++23 -O2 "$ROOT/build.mcpp" -o "$BUILD_PROGRAM"; then
    echo "fail-closed tests could not compile build.mcpp with ${CXX_BIN}." >&2
    echo "  build.mcpp imports std/mcpp/mcpplibs.os; run 'mcpp build --configure-only' so" >&2
    echo "  target/.build-mcpp/build.mcpp.exe is fresh, then rerun this script." >&2
    exit 1
  fi
fi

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

# A keyed marker names both axes; legacy single-line markers name only the
# backend and take the build target as the platform.
make_install "$BUILD_WORK/install-opengl" "platform=${HOST_OS}\nbackend=opengl\n"
make_install "$BUILD_WORK/install-empty" ''
make_install "$BUILD_WORK/install-nomarker" '__absent__'
make_install "$BUILD_WORK/install-whitespace" '  \n\t\n'
make_install "$BUILD_WORK/install-crlf" "platform=${HOST_OS}\r\nbackend=opengl\r\n"
make_install "$BUILD_WORK/install-spaces" " platform = ${HOST_OS} \n backend = opengl \n"
make_install "$BUILD_WORK/install-legacy-opengl" 'opengl\n'
make_install "$BUILD_WORK/install-legacy-crlf" 'opengl\r\n'
make_install "$BUILD_WORK/install-legacy-vulkan" 'vulkan\n'
make_install "$BUILD_WORK/install-legacy-d3d12" 'd3d12\n'
make_install "$BUILD_WORK/install-legacy-metal" 'metal\n'
make_install "$BUILD_WORK/install-bogus" "platform=${HOST_OS}\nbackend=bogus\n"
make_install "$BUILD_WORK/install-bogus-legacy" 'bogus\n'
make_install "$BUILD_WORK/install-mismatch" "platform=${OTHER_OS}\nbackend=opengl\n"
make_install "$BUILD_WORK/install-unknown-platform" 'platform=plan9\nbackend=opengl\n'
make_install "$BUILD_WORK/install-missing-platform" 'backend=opengl\n'
make_install "$BUILD_WORK/install-missing-backend" "platform=${HOST_OS}\n"
make_install "$BUILD_WORK/install-unknown-key" "platform=${HOST_OS}\nbackend=opengl\nflavor=x\n"
make_install "$BUILD_WORK/install-duplicate" "platform=${HOST_OS}\nplatform=${HOST_OS}\nbackend=opengl\n"
make_install "$BUILD_WORK/install-multi-legacy" 'opengl\nvulkan\n'
make_install "$BUILD_WORK/install-win-vulkan" 'platform=windows\nbackend=vulkan\n'
make_install "$BUILD_WORK/install-win-d3d12" 'platform=windows\nbackend=d3d12\n'
make_install "$BUILD_WORK/install-mac-metal" 'platform=macos\nbackend=metal\n'
make_install "$BUILD_WORK/install-mac-vulkan" 'platform=macos\nbackend=vulkan\n'
make_install "$BUILD_WORK/install-linux-vulkan" 'platform=linux\nbackend=vulkan\n'
make_install "$BUILD_WORK/tp-select/_install" "platform=${HOST_OS}\nbackend=opengl\n"
make_install "$BUILD_WORK/tp-select/_install-windows" 'platform=windows\nbackend=d3d12\n'
make_install "$BUILD_WORK/tp-host/_install" "platform=${HOST_OS}\nbackend=opengl\n"
make_install "$BUILD_WORK/tp-other/_install" "platform=${OTHER_OS}\nbackend=opengl\n"

# Runs the build program with a manifest directory outside the repository so
# only the explicit environment selects an install tree. The target OS is the
# same value mcpp sets for a real build program: mcpp::target_os() reads it.
run_build() {
  local name="$1"
  shift
  env -u LUME_THIRDPARTY_DIR -u LUME_INSTALL_DIR MCPP_MANIFEST_DIR="$BUILD_WORK/project" \
    MCPP_TARGET_OS="$HOST_OS" "$@" "$BUILD_PROGRAM" >"$BUILD_WORK/$name.out" 2>"$BUILD_WORK/$name.err"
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

# Like expect_build_pass but requires every literal line in `required_lines`
# (a '|'-separated list), which is how the per-backend link sets are asserted:
# every line is an exact `mcpp:link-lib=<name>` or `mcpp:link-flag=<flag>`.
expect_build_pass_lines() {
  local name="$1" required_lines="$2" absent_pattern="$3"
  shift 3
  local status=0
  run_build "$name" "$@" || status=$?
  local ok=1
  if [[ "$status" -ne 0 ]]; then
    ok=0
    echo "  expected success, got status $status"
    sed 's/^/  err: /' "$BUILD_WORK/$name.err"
  fi
  local IFS='|'
  local line=""
  for line in $required_lines; do
    [[ -n "$line" ]] || continue
    if ! grep -Eqx "$line" "$BUILD_WORK/$name.out"; then
      ok=0
      echo "  stdout missing line: $line"
    fi
  done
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

TP_EMPTY="$BUILD_WORK/tp-empty"
OPENGL_INSTALL="$BUILD_WORK/install-opengl"
OPENGL_ARGS=(LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$OPENGL_INSTALL")

# --- marker parsing: valid keyed, legacy, empty and absent markers ----------
expect_build_pass build-opengl 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' "${OPENGL_ARGS[@]}"
expect_build_pass build-empty-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-empty"
expect_build_pass build-absent-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-nomarker"
expect_build_pass build-whitespace-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-whitespace"
expect_build_pass build-crlf-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-crlf"
expect_build_pass build-spaces-marker 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-spaces"
expect_build_pass build-legacy-opengl 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-opengl"
expect_build_pass build-legacy-crlf 'mcpp:cfg=LUME_BACKEND_OPENGL' \
  'LUME_BACKEND_VULKAN|LUME_BACKEND_D3D12|LUME_BACKEND_METAL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-crlf"
expect_build_pass build-rerun-marker 'mcpp:rerun-if-changed=.*install-opengl.*lume_backend.txt' '' \
  "${OPENGL_ARGS[@]}"

# --- marker parsing: malformed, mismatched, incomplete and unsupported -----
expect_build_fail build-mismatch 'does not match the build target' 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-mismatch"
expect_build_fail build-unknown-platform 'does not match the build target' 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-unknown-platform"
expect_build_fail build-missing-platform "missing the 'platform=' line" 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-missing-platform"
expect_build_fail build-missing-backend "missing the 'backend=' line" 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-missing-backend"
expect_build_fail build-unknown-key "unknown key 'flavor'" 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-unknown-key"
expect_build_fail build-duplicate-key "duplicate 'platform=' line" 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-duplicate"
expect_build_fail build-multi-legacy 'Invalid Lume backend marker' 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-multi-legacy"
expect_build_fail build-bogus-marker 'Unknown Lume backend marker .bogus.' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-bogus"
expect_build_fail build-bogus-legacy 'Unknown Lume backend marker .bogus.' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-bogus-legacy"
expect_build_fail build-bogus-values 'allowed values are opengl, vulkan, d3d12, and metal' \
  'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-bogus"

# --- missing install tree and override selection ----------------------------
expect_build_fail build-missing-tree 'native install tree is missing' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR=
expect_build_fail build-missing-tree-action 'build-thirdparty.sh' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR=
expect_build_fail build-missing-override 'native install tree is missing' 'LUME_BACKEND_OPENGL' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/missing-install"
expect_build_pass_lines build-override-select \
  'mcpp:cfg=LUME_BACKEND_OPENGL|mcpp:include-dir=.*install-opengl.*include' \
  'LUME_BACKEND_(VULKAN|D3D12|METAL)' \
  LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$OPENGL_INSTALL"

# --- native tree selection: _install-windows on Windows, _install elsewhere -
expect_build_pass_lines build-host-tree \
  "mcpp:cfg=LUME_BACKEND_OPENGL|mcpp:include-dir=.*tp-host.*_install.*include" \
  'LUME_BACKEND_(VULKAN|D3D12|METAL)' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-host" LUME_INSTALL_DIR=
expect_build_fail build-other-platform-tree 'does not match the build target' 'LUME_BACKEND_' \
  LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-other" LUME_INSTALL_DIR=

# --- per-backend link sets and bridge source selection ----------------------
COMMON_WIN_LIBS="mcpp:link-lib=gdi32|mcpp:link-lib=user32|mcpp:link-lib=dwmapi|mcpp:link-lib=imm32|mcpp:link-lib=shlwapi|mcpp:link-lib=ole32|mcpp:link-lib=uuid|mcpp:link-lib=windowscodecs|mcpp:link-lib=dwrite|mcpp:link-lib=bcrypt|mcpp:link-lib=ws2_32"
MAC_FRAMEWORKS="mcpp:link-flag=-Wl,-framework,Cocoa|mcpp:link-flag=-Wl,-framework,Foundation|mcpp:link-flag=-Wl,-framework,QuartzCore|mcpp:link-flag=-Wl,-framework,CoreGraphics"
case "$HOST_OS" in
  windows)
    expect_build_pass_lines build-opengl-bridge-source \
      'mcpp:source=.*tgfx_bridge_win32_wgl\.cxx|mcpp:cfg=LUME_BACKEND_OPENGL' \
      'tgfx_bridge_(win32_vulkan|win32_d3d12|linux_egl|macos_cgl|macos_metal|stub)\.(cxx|mm)' \
      "${OPENGL_ARGS[@]}"
    expect_build_pass_lines build-windows-opengl-libs \
      "${COMMON_WIN_LIBS}|mcpp:link-lib=opengl32" \
      '^mcpp:link-lib=(d3d12|dcomp|d3dcompiler|dxgi|d3d11)$' \
      "${OPENGL_ARGS[@]}"
    expect_build_pass_lines build-win-vulkan \
      'mcpp:cfg=LUME_BACKEND_VULKAN|mcpp:source=.*tgfx_bridge_win32_vulkan\.cxx' \
      'LUME_BACKEND_(OPENGL|D3D12|METAL)|tgfx_bridge_(win32_wgl|win32_d3d12)\.cxx' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-vulkan"
    expect_build_pass_lines build-windows-vulkan-libs "${COMMON_WIN_LIBS}" \
      '^mcpp:link-lib=(opengl32|d3d12|dcomp|d3dcompiler|dxgi|d3d11)$' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-vulkan"
    expect_build_pass_lines build-win-d3d12 \
      'mcpp:cfg=LUME_BACKEND_D3D12|mcpp:source=.*tgfx_bridge_win32_d3d12\.cxx' \
      'LUME_BACKEND_(OPENGL|VULKAN|METAL)|tgfx_bridge_(win32_wgl|win32_vulkan)\.cxx' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-d3d12"
    expect_build_pass_lines build-windows-d3d12-libs \
      "${COMMON_WIN_LIBS}|mcpp:link-lib=d3d12|mcpp:link-lib=dcomp|mcpp:link-lib=d3dcompiler|mcpp:link-lib=dxgi" \
      '^mcpp:link-lib=(opengl32|d3d11)$' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-d3d12"
    expect_build_fail build-windows-rejects-metal 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-mac-metal"
    expect_build_pass build-legacy-vulkan 'mcpp:cfg=LUME_BACKEND_VULKAN' \
      'LUME_BACKEND_(OPENGL|D3D12|METAL)' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-vulkan"
    expect_build_pass build-legacy-d3d12 'mcpp:cfg=LUME_BACKEND_D3D12' \
      'LUME_BACKEND_(OPENGL|VULKAN|METAL)' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-d3d12"
    expect_build_fail build-legacy-metal 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-metal"
    expect_build_pass_lines build-windows-select \
      'mcpp:cfg=LUME_BACKEND_D3D12|mcpp:source=.*tgfx_bridge_win32_d3d12\.cxx|mcpp:include-dir=.*tp-select.*_install-windows.*include|mcpp:link-lib=dcomp|mcpp:link-lib=d3d12' \
      'LUME_BACKEND_(OPENGL|VULKAN|METAL)|tgfx_bridge_(win32_wgl|win32_vulkan)\.cxx' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-select" LUME_INSTALL_DIR=
    expect_build_fail build-windows-rejects-linux-tree 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/tp-other/_install"
    ;;
  linux)
    expect_build_pass_lines build-linux-bridge-source \
      'mcpp:source=.*tgfx_bridge_linux_egl\.cxx|mcpp:cfg=LUME_BACKEND_OPENGL' \
      'tgfx_bridge_(win32_wgl|win32_vulkan|win32_d3d12|macos_cgl|macos_metal|stub)\.(cxx|mm)' \
      "${OPENGL_ARGS[@]}"
    expect_build_pass_lines build-linux-libs \
      'mcpp:link-lib=X11|mcpp:link-lib=EGL|mcpp:link-lib=GLESv2' \
      '^mcpp:link-lib=(opengl32|d3d12|dcomp|d3dcompiler|dxgi|d3d11)$' \
      "${OPENGL_ARGS[@]}"
    expect_build_fail build-linux-rejects-vulkan 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-linux-vulkan"
    expect_build_fail build-legacy-vulkan 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-vulkan"
    expect_build_fail build-legacy-d3d12 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-d3d12"
    expect_build_fail build-legacy-metal 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-metal"
    expect_build_fail build-win-vulkan-mismatch 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-vulkan"
    expect_build_pass_lines build-host-select \
      'mcpp:cfg=LUME_BACKEND_OPENGL|mcpp:source=.*tgfx_bridge_linux_egl\.cxx|mcpp:include-dir=.*tp-select.*_install.*include' \
      'LUME_BACKEND_(VULKAN|D3D12|METAL)' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-select" LUME_INSTALL_DIR=
    expect_build_fail build-linux-rejects-windows-tree 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/tp-select/_install-windows"
    ;;
  macos)
    expect_build_pass_lines build-macos-cgl-bridge-source \
      'mcpp:source=.*tgfx_bridge_macos_cgl\.mm|mcpp:cfg=LUME_BACKEND_OPENGL' \
      'tgfx_bridge_(win32_wgl|win32_vulkan|win32_d3d12|linux_egl|macos_metal|stub)\.(cxx|mm)' \
      "${OPENGL_ARGS[@]}"
    expect_build_pass_lines build-macos-cgl-libs \
      "${MAC_FRAMEWORKS}|mcpp:link-flag=-Wl,-framework,OpenGL" \
      'framework,(Metal|MetalKit)|^mcpp:link-lib=(opengl32|d3d12|dcomp|d3dcompiler|dxgi|d3d11)$' \
      "${OPENGL_ARGS[@]}"
    expect_build_pass_lines build-mac-metal \
      'mcpp:cfg=LUME_BACKEND_METAL|mcpp:source=.*tgfx_bridge_macos_metal\.mm|mcpp:link-flag=-Wl,-framework,Metal|mcpp:link-flag=-Wl,-framework,MetalKit' \
      'LUME_BACKEND_(OPENGL|VULKAN|D3D12)|tgfx_bridge_macos_cgl\.mm|framework,OpenGL' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-mac-metal"
    expect_build_pass_lines build-macos-metal-libs \
      "${MAC_FRAMEWORKS}|mcpp:link-flag=-Wl,-framework,Metal|mcpp:link-flag=-Wl,-framework,MetalKit" \
      'framework,OpenGL|^mcpp:link-lib=(opengl32|d3d12|dcomp|d3dcompiler|dxgi|d3d11)$' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-mac-metal"
    expect_build_fail build-macos-rejects-vulkan 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-mac-vulkan"
    expect_build_pass build-legacy-metal 'mcpp:cfg=LUME_BACKEND_METAL' \
      'LUME_BACKEND_(OPENGL|VULKAN|D3D12)' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-metal"
    expect_build_fail build-legacy-vulkan 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-vulkan"
    expect_build_fail build-legacy-d3d12 'has no Tgfx bridge' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-legacy-d3d12"
    expect_build_fail build-win-vulkan-mismatch 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$TP_EMPTY" LUME_INSTALL_DIR="$BUILD_WORK/install-win-vulkan"
    expect_build_pass_lines build-host-select \
      'mcpp:cfg=LUME_BACKEND_OPENGL|mcpp:source=.*tgfx_bridge_macos_cgl\.mm|mcpp:include-dir=.*tp-select.*_install.*include' \
      'LUME_BACKEND_(VULKAN|D3D12|METAL)' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-select" LUME_INSTALL_DIR=
    expect_build_fail build-macos-rejects-windows-tree 'does not match the build target' 'LUME_BACKEND_' \
      LUME_THIRDPARTY_DIR="$BUILD_WORK/tp-empty" LUME_INSTALL_DIR="$BUILD_WORK/tp-select/_install-windows"
    ;;
esac

# ---------------------------------------------------------------------------
# package-release.sh against a temporary repository and a fake source-archive step
# ---------------------------------------------------------------------------
PKG_WORK="$WORK/pkg"
mkdir -p "$PKG_WORK/pkg-src/weiwei201906.lume-$VERSION"
printf 'README\n' >"$PKG_WORK/pkg-src/weiwei201906.lume-$VERSION/README.md"
tar -czf "$PKG_WORK/fake-source.tar.gz" -C "$PKG_WORK/pkg-src" \
  "weiwei201906.lume-$VERSION"

cat >"$PKG_WORK/fake-make-source-archive.sh" <<'SHIM'
#!/usr/bin/env bash
set -uo pipefail
echo "fake make-source-archive: $*"
case "${FAKE_ARCHIVE_MODE:-fail}" in
  fail)
    echo "simulated source archive failure" >&2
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
    # package-release.sh must remove the stale publish archive before invoking
    # the source-archive step, and must leave the previous final archive until
    # the replacement has been verified.
    if [[ -e "target/dist/lume-$FAKE_VERSION.tar.gz" ]]; then
      echo "fake make-source-archive: stale publish archive was not removed" >&2
      exit 42
    fi
    if [[ ! -f "target/dist/weiwei201906.lume-$FAKE_VERSION.tar.gz" ]] ||
       ! grep -q FINAL_SENTINEL "target/dist/weiwei201906.lume-$FAKE_VERSION.tar.gz"; then
      echo "fake make-source-archive: final namespaced archive was deleted or modified" >&2
      exit 43
    fi
    mkdir -p target/dist
    cp "$FAKE_TARBALL" "target/dist/lume-$FAKE_VERSION.tar.gz"
    exit 0
    ;;
  *)
    echo "fake make-source-archive: unknown mode ${FAKE_ARCHIVE_MODE}" >&2
    exit 91
    ;;
esac
SHIM
chmod +x "$PKG_WORK/fake-make-source-archive.sh"

make_repo() {
  local dir="$1"
  rm -rf "$dir"
  mkdir -p "$dir/scripts" "$dir/thirdparty/taitank/src" "$dir/thirdparty/_install/lib" \
    "$dir/thirdparty/_install/include" "$dir/target/dist"
  cp "$ROOT/scripts/package-release.sh" "$dir/scripts/"
  cp "$PKG_WORK/fake-make-source-archive.sh" "$dir/scripts/make-source-archive.sh"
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
  env PATH="$PATH" PYTHON="$PYTHON_BIN" FAKE_ARCHIVE_MODE="$mode" \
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
expect_package_failure package-archive-failure "$REPO" fail 'source archive creation failed'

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
  if ! grep -q "weiwei201906.lume-$VERSION/thirdparty/_install/lib/tgfx.a" <<<"$LISTING"; then
    ok=0
    echo "  archive is missing its Linux tgfx payload"
  fi
  if ! grep -q "weiwei201906.lume-$VERSION/taitank-src/taitank.h" <<<"$LISTING"; then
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
