#!/usr/bin/env bash
# Build the native thirdparty stack (Tgfx plus its pinned FreeType, glog, and
# the small vendor libraries Tgfx needs) and install it under thirdparty/_install.
#
# Environment:
#   LUME_BUILD_JOBS  cmake --build parallelism. Defaults to the available CPUs
#                    capped at 8 (the compile units are memory hungry, and CI
#                    runners have 4 vCPUs / 16 GB). Any positive integer
#                    overrides it; workflows pass an explicit value.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
THIRDPARTY="${LUME_THIRDPARTY_DIR:-${ROOT}/thirdparty}"
BUILD_DIR="${LUME_BUILD_DIR:-${THIRDPARTY}/_build}"
INSTALL_DIR="${LUME_INSTALL_DIR:-${THIRDPARTY}/_install}"

detect_cpus() {
  local count=""
  if command -v nproc >/dev/null 2>&1; then
    count="$(nproc 2>/dev/null || true)"
  fi
  if [[ ! "${count}" =~ ^[1-9][0-9]*$ ]] && command -v getconf >/dev/null 2>&1; then
    count="$(getconf _NPROCESSORS_ONLN 2>/dev/null || true)"
  fi
  if [[ ! "${count}" =~ ^[1-9][0-9]*$ ]] && command -v sysctl >/dev/null 2>&1; then
    count="$(sysctl -n hw.ncpu 2>/dev/null || true)"
  fi
  if [[ "${count}" =~ ^[1-9][0-9]*$ ]]; then
    printf '%s' "${count}"
  else
    printf '2'
  fi
}

if [[ -z "${LUME_BUILD_JOBS:-}" ]]; then
  BUILD_JOBS="$(detect_cpus)"
  if (( BUILD_JOBS > 8 )); then
    BUILD_JOBS=8
  fi
else
  BUILD_JOBS="${LUME_BUILD_JOBS}"
  if [[ ! "${BUILD_JOBS}" =~ ^[1-9][0-9]*$ ]]; then
    echo "thirdparty: LUME_BUILD_JOBS must be a positive integer, got '${LUME_BUILD_JOBS}'" >&2
    exit 1
  fi
fi
export LUME_BUILD_JOBS="${BUILD_JOBS}"

if [[ ! -d "${THIRDPARTY}/tgfx" ]]; then
  echo "thirdparty/tgfx is missing; run scripts/bootstrap.sh first" >&2
  exit 1
fi

# tgfx's CMake includes these generated shims; they are never committed.
mkdir -p "${THIRDPARTY}/tgfx/third_party/vendor_tools"
cp "${THIRDPARTY}/stubs/vendor.cmake" "${THIRDPARTY}/tgfx/third_party/vendor_tools/vendor.cmake"

BACKEND="${LUME_BACKEND:-auto}"
# FreeType comes from Tgfx's DEPS pin and is fetched for every backend; the
# shader payloads are fetched only for the backends that need them.
"${ROOT}/scripts/fetch-backend-deps.sh" "${BACKEND}"
if [[ "${BACKEND}" == "opengl" || "${BACKEND}" == "auto" ]]; then
  # Keep tgfx's configure-time shaderc sync out of the OpenGL build.
  mkdir -p "${THIRDPARTY}/tgfx/third_party/shaderc/third_party/glslang"
fi

CMAKE_ARGS=(
  -S "${THIRDPARTY}"
  -B "${BUILD_DIR}"
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_INSTALL_PREFIX="${INSTALL_DIR}"
  -DLUME_BACKEND="${BACKEND}"
)

if [[ -n "${LUME_PYTHON:-}" ]]; then
  CMAKE_ARGS+=(-DPython_EXECUTABLE="${LUME_PYTHON}" -DPython3_EXECUTABLE="${LUME_PYTHON}")
elif command -v python3 >/dev/null 2>&1; then
  CMAKE_ARGS+=(-DPython_EXECUTABLE="$(command -v python3)" -DPython3_EXECUTABLE="$(command -v python3)")
elif command -v python >/dev/null 2>&1; then
  CMAKE_ARGS+=(-DPython_EXECUTABLE="$(command -v python)" -DPython3_EXECUTABLE="$(command -v python)")
fi

if [[ -n "${CMAKE_GENERATOR:-}" ]]; then
  CMAKE_ARGS+=(-G "${CMAKE_GENERATOR}")
fi

if [[ -n "${CC:-}" ]]; then
  CMAKE_ARGS+=(-DCMAKE_C_COMPILER="${CC}")
fi
if [[ -n "${CXX:-}" ]]; then
  CMAKE_ARGS+=(-DCMAKE_CXX_COMPILER="${CXX}")
fi

if [[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* ]]; then
  if [[ -z "${CMAKE_GENERATOR:-}" ]]; then
    CMAKE_ARGS+=(-G "MinGW Makefiles")
  fi
  if [[ -z "${CMAKE_MAKE_PROGRAM:-}" ]]; then
    if command -v mingw32-make >/dev/null 2>&1; then
      CMAKE_ARGS+=(-DCMAKE_MAKE_PROGRAM="$(command -v mingw32-make)")
    else
      echo "mingw32-make not found; set CMAKE_MAKE_PROGRAM" >&2
      exit 1
    fi
  else
    CMAKE_ARGS+=(-DCMAKE_MAKE_PROGRAM="${CMAKE_MAKE_PROGRAM}")
  fi
  if [[ "${BACKEND}" == "d3d12" ]]; then
    DCOMP_LIB="$("${CXX:-g++}" -print-file-name=libdcomp.a 2>/dev/null || true)"
    if [[ -f "${DCOMP_LIB}" ]]; then
      CMAKE_ARGS+=(-DDCOMP_LIB="${DCOMP_LIB}")
      CMAKE_ARGS+=(-DCMAKE_LIBRARY_PATH="$(dirname "${DCOMP_LIB}")")
    fi
  fi
fi

started=$SECONDS
cmake "${CMAKE_ARGS[@]}"
cmake --build "${BUILD_DIR}" --parallel "${BUILD_JOBS}"
cmake --install "${BUILD_DIR}"

echo "thirdparty installed at ${INSTALL_DIR} in $((SECONDS - started))s with ${BUILD_JOBS} job(s)"
