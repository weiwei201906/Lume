#!/usr/bin/env bash
# Build the native thirdparty stack (Tgfx, FreeType, gflags, and the small
# vendor libraries Tgfx needs) and install it under thirdparty/_install.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
THIRDPARTY="${LUME_THIRDPARTY_DIR:-${ROOT}/thirdparty}"
BUILD_DIR="${LUME_BUILD_DIR:-${THIRDPARTY}/_build}"
INSTALL_DIR="${LUME_INSTALL_DIR:-${THIRDPARTY}/_install}"

if [[ ! -d "${THIRDPARTY}/tgfx" ]]; then
  echo "thirdparty/tgfx is missing; run scripts/bootstrap.sh first" >&2
  exit 1
fi

# tgfx's CMake includes these generated shims; they are never committed.
mkdir -p "${THIRDPARTY}/tgfx/third_party/vendor_tools"
cp "${THIRDPARTY}/stubs/vendor.cmake" "${THIRDPARTY}/tgfx/third_party/vendor_tools/vendor.cmake"

# Apple's FreeType headers expose unsigned pointer fields where Tgfx's
# FTPath.cpp uses signed FreeType 2 types. Apply the small source fix so the
# upstream -Werror build stays clean on Clang.
TGFX_FREETYPE_PATCH="${THIRDPARTY}/patches/tgfx-freetype-sign.patch"
if [[ -f "${TGFX_FREETYPE_PATCH}" ]]; then
  if git -C "${THIRDPARTY}/tgfx" apply --reverse --check "${TGFX_FREETYPE_PATCH}" >/dev/null 2>&1; then
    :
  else
    git -C "${THIRDPARTY}/tgfx" apply "${TGFX_FREETYPE_PATCH}"
  fi
fi

BACKEND="${LUME_BACKEND:-auto}"
if [[ "${BACKEND}" != "opengl" && "${BACKEND}" != "auto" ]]; then
  "${ROOT}/scripts/fetch-backend-deps.sh" "${BACKEND}"
else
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

cmake "${CMAKE_ARGS[@]}"
cmake --build "${BUILD_DIR}" --parallel "${LUME_BUILD_JOBS:-2}"
cmake --install "${BUILD_DIR}"

echo "thirdparty installed at ${INSTALL_DIR}"
