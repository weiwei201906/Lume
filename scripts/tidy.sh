#!/usr/bin/env bash
# Run clang-tidy over Lume.
#
# GCC 16 does not expose the standard-library BMI to clang-tidy, so this script
# builds a temporary header-only unity translation unit from the module
# sources, strips module/import directives, and lets clang-tidy analyze the
# same bodies with the .clang-tidy policy. The real module build remains the
# authority for module semantics.
#
# Source discovery uses git ls-files, so a new tracked source cannot be skipped
# silently. Every tracked *.cpp/*.cppm is classified as linted or excluded:
#
#   src/*.cppm, src/*.cpp      library sources; concatenated into one unity TU
#                              (the interfaces are topologically sorted from
#                              their imports, so new modules need no list edit)
#   tests/*.cpp                one translation unit each
#   platform/stub.cpp, platform/macos_bridge.cpp
#                              portable adapters; one translation unit each
#   platform/linux.cpp         linted when the X11/EGL/GLES headers are present
#                              (the CI tidy job installs them); otherwise it is
#                              a documented exclusion for this host
#
# Documented exclusions:
#
#   - platform/macos.mm is Objective-C++; the C++ tidy pass does not cover it.
#   - platform/win32.cpp is the Windows native adapter. It needs the Windows
#     SDK headers (windows.h, dwmapi.h, ...), is compiled and exercised by the
#     Windows build, and is not portable enough for this host-agnostic gate.
#   - platform/linux.cpp is excluded only when the X11/EGL/GLES development
#     headers are unavailable (for example on a Windows host). Set
#     LUME_LINUX_INCLUDE to the prefix that contains X11/, EGL/, and GLES2/ to
#     lint it there; CI installs libx11-dev and libegl1-mesa-dev.
#   - thirdparty/** is vendored or checked out as submodules; each project owns
#     its own lint configuration.
#
# A tracked *.cpp/*.cppm that is neither linted nor matched by one of these
# documented exclusions fails the gate, so a new source must be classified.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

CLANG_TIDY="${CLANG_TIDY:-$(command -v clang-tidy || true)}"
if [[ -z "${CLANG_TIDY}" ]]; then
  echo "clang-tidy not found; set CLANG_TIDY" >&2
  exit 1
fi

CXX_BIN="${CXX:-$(command -v g++ || true)}"
if [[ -z "${CXX_BIN}" ]]; then
  echo "g++ not found; set CXX to the toolchain C++ compiler" >&2
  exit 1
fi

TIDY_DIR="${ROOT}/.tidy"
rm -rf "${TIDY_DIR}"
mkdir -p "${TIDY_DIR}"

cat > "${TIDY_DIR}/std.hpp" <<'EOF'
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <print>
#include <ranges>
#include <semaphore>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
EOF

# src/embedder/embedder_common.cpp includes the tgfx headers. Fail with an
# actionable message instead of a wall of missing-header errors when the
# submodules are absent.
TGFX_INCLUDE=""
for candidate in "${ROOT}/thirdparty/_install/include" "${ROOT}/thirdparty/tgfx/include"; do
  if [[ -f "${candidate}/tgfx/core/Canvas.h" ]]; then
    TGFX_INCLUDE="${candidate}"
    break
  fi
done
if [[ -z "${TGFX_INCLUDE}" ]]; then
  echo "tidy: tgfx headers not found; initialize the thirdparty submodules and build them" >&2
  exit 1
fi

# The Linux adapter includes X11 and EGL headers from the host. Lint it when
# they are installed (CI installs libx11-dev and libegl1-mesa-dev); without
# them it stays in the documented exclusion list. LUME_LINUX_INCLUDE mirrors
# build.mcpp, so a custom Linux sysroot can be linted too.
LINUX_INCLUDE="${LUME_LINUX_INCLUDE:-/usr/include}"
LINUX_ADAPTER_AVAILABLE=0
if [[ -f "${LINUX_INCLUDE}/X11/Xlib.h" && -f "${LINUX_INCLUDE}/EGL/egl.h" &&
      -f "${LINUX_INCLUDE}/EGL/eglext.h" && -f "${LINUX_INCLUDE}/GLES2/gl2.h" ]]; then
  LINUX_ADAPTER_AVAILABLE=1
fi
LINUX_INCLUDE_ARGS=()
if [[ "${LINUX_INCLUDE}" != "/usr/include" ]]; then
  LINUX_INCLUDE_ARGS+=(-isystem "${LINUX_INCLUDE}")
fi

# --- Source discovery -------------------------------------------------------

SOURCE_FILES=()
while IFS= read -r file; do
  SOURCE_FILES+=("${file}")
done < <(git ls-files '*.cpp' '*.cppm')

LIBRARY_INTERFACES=()
LIBRARY_IMPLEMENTATIONS=()
PROGRAM_SOURCES=()
ADAPTER_SOURCES=()

# Adapters linted on this host. The portable stub and bridge only need the
# tgfx headers; the Linux adapter joins them when X11/EGL headers are
# installed. The Windows adapter stays in the documented exclusion list above.
ADAPTER_ALLOWLIST=(platform/stub.cpp platform/macos_bridge.cpp)
if (( LINUX_ADAPTER_AVAILABLE )); then
  ADAPTER_ALLOWLIST+=(platform/linux.cpp)
fi

for file in "${SOURCE_FILES[@]}"; do
  case "${file}" in
    src/*.cppm) LIBRARY_INTERFACES+=("${file}") ;;
    src/*.cpp) LIBRARY_IMPLEMENTATIONS+=("${file}") ;;
    tests/*.cpp) PROGRAM_SOURCES+=("${file}") ;;
    platform/*.cpp)
      if [[ " ${ADAPTER_ALLOWLIST[*]} " == *" ${file} "* ]]; then
        ADAPTER_SOURCES+=("${file}")
      fi
      ;;
    thirdparty/*) ;;
    *) ;;
  esac
done

LINTED_SOURCES=(
  "${LIBRARY_INTERFACES[@]}"
  "${LIBRARY_IMPLEMENTATIONS[@]}"
  "${PROGRAM_SOURCES[@]}"
  "${ADAPTER_SOURCES[@]}"
)

# Every tracked C++ source must be linted or matched by a documented exclusion.
# The patterns mirror the list at the top of this file; anything else means a
# new source was committed without being classified.
EXCLUDED_SOURCES=()
UNCOVERED_SOURCES=()
for file in "${SOURCE_FILES[@]}"; do
  if [[ " ${LINTED_SOURCES[*]} " == *" ${file} "* ]]; then
    continue
  fi
  case "${file}" in
    platform/*.cpp) EXCLUDED_SOURCES+=("${file}") ;;
    thirdparty/*) EXCLUDED_SOURCES+=("${file}") ;;
    *) UNCOVERED_SOURCES+=("${file}") ;;
  esac
done
if (( ${#UNCOVERED_SOURCES[@]} > 0 )); then
  echo "tidy: tracked sources are neither linted nor documented as excluded:" >&2
  printf '  %s\n' "${UNCOVERED_SOURCES[@]}" >&2
  echo "Add them to the discovery rules or to the documented exclusion list." >&2
  exit 1
fi

# The unity TU lives in .tidy, so quoted project includes (for example
# src/embedder/text_blob_cache.h) no longer resolve relative to their original
# directory. Add every linted source directory to the include path.
PROJECT_INCLUDE_ARGS=()
while IFS= read -r dir; do
  [[ -n "${dir}" ]] && PROJECT_INCLUDE_ARGS+=(-I"${ROOT}/${dir}")
done < <(printf '%s\n' "${LINTED_SOURCES[@]}" | xargs -n 1 dirname | sort -u)

# Generates one .tidy translation unit path from a repository-relative source.
tu_path() {
  local name="${1%.*}"
  printf '%s/%s.cpp' "${TIDY_DIR}" "${name//\//_}"
}

# Print a source with module and import directives stripped. The remaining
# bodies are what clang-tidy analyzes.
strip_source() {
  sed -E \
    -e '/^[[:space:]]*module[[:space:]]*;/d' \
    -e '/^[[:space:]]*(export[[:space:]]+)?module[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e '/^[[:space:]]*export[[:space:]]+import[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e '/^[[:space:]]*import[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e 's/^[[:space:]]*export[[:space:]]+//' \
    "$1"
}

# The unity TU is order sensitive: an interface concatenated before the
# interfaces it imports fails to parse once the imports are stripped.
# Topologically sort the interfaces from their import directives so a new
# module is placed correctly without a hand-maintained list. tsort consumes
# "before after" pairs and is part of coreutils (POSIX).
module_name() {
  sed -nE 's/^[[:space:]]*(export[[:space:]]+)?module[[:space:]]+([A-Za-z0-9_.:]+)[[:space:]]*;.*/\2/p' \
    "$1" | head -n 1
}

module_imports() {
  sed -nE 's/^[[:space:]]*(export[[:space:]]+)?import[[:space:]]+([A-Za-z0-9_.:]+)[[:space:]]*;.*/\2/p' \
    "$1"
}

declare -A MODULE_FILE=()
for file in "${LIBRARY_INTERFACES[@]}"; do
  module="$(module_name "${file}")"
  if [[ -n "${module}" ]]; then
    MODULE_FILE["${module}"]="${file}"
  fi
done

ORDER_FILE="${TIDY_DIR}/interface-order.txt"
if ! {
  for file in "${LIBRARY_INTERFACES[@]}"; do
    echo ".root ${file}"
    while IFS= read -r imported; do
      dependency="${MODULE_FILE[${imported}]:-}"
      if [[ -n "${dependency}" && "${dependency}" != "${file}" ]]; then
        echo "${dependency} ${file}"
      fi
    done < <(module_imports "${file}")
  done
} | sort -u | tsort | grep -vx '.root' > "${ORDER_FILE}"; then
  echo "tidy: could not order the module interfaces; check for an import cycle" >&2
  exit 1
fi
ORDERED_INTERFACES=()
while IFS= read -r file; do
  ORDERED_INTERFACES+=("${file}")
done < "${ORDER_FILE}"

{
  echo '#pragma once'
  echo '#include "std.hpp"'
  for file in "${ORDERED_INTERFACES[@]}" "${LIBRARY_IMPLEMENTATIONS[@]}"; do
    echo "// ---- ${file} ----"
    strip_source "${file}"
  done
} > "${TIDY_DIR}/library.hpp"

echo '#include "library.hpp"' > "${TIDY_DIR}/library.cpp"

INCLUDES=()
while IFS= read -r dir; do
  [[ -n "${dir}" ]] && INCLUDES+=("-isystem" "${dir}")
done < <("${CXX_BIN}" -E -x c++ - -v </dev/null 2>&1 |
  sed -n '/#include <...> search starts here:/,/End of search list./p' |
  sed '1d;$d' | sed 's/^ //')

TARGET_ARGS=()
case "$(uname -s)" in
  MINGW*|MSYS*) TARGET_ARGS+=(--target=x86_64-w64-windows-gnu) ;;
esac

COMMON_ARGS=(
  "${TARGET_ARGS[@]}"
  -std=c++23
  -x c++
  -I"${ROOT}/src"
  -I"${ROOT}/platform"
  -I"${ROOT}/thirdparty/_install/include"
  -I"${ROOT}/thirdparty/tgfx/include"
  -I"${ROOT}/thirdparty/_build/gflags/include"
  -I"${ROOT}/thirdparty/gflags/src"
  -I"${ROOT}/thirdparty/glog/src"
  -I"${ROOT}/thirdparty/_build/glog"
  -I"${ROOT}/thirdparty/freetype/include"
  -I"${ROOT}/thirdparty/taitank/src"
  -DGLOG_USE_GLOG_EXPORT
  "${PROJECT_INCLUDE_ARGS[@]}"
  "${INCLUDES[@]}"
  "${LINUX_INCLUDE_ARGS[@]}"
)

status=0
run_tidy() {
  local file="$1"
  echo "clang-tidy ${file}"
  if ! "${CLANG_TIDY}" --config-file="${ROOT}/.clang-tidy" "${file}" -- "${COMMON_ARGS[@]}" 2>&1; then
    status=1
  fi
}

# 1. Library sources: one unity TU, in interface dependency order.
run_tidy "${TIDY_DIR}/library.cpp"

# 2. Portable native adapters: one TU each, after the std declarations.
for file in "${ADAPTER_SOURCES[@]}"; do
  target="$(tu_path "${file}")"
  {
    echo '#include "std.hpp"'
    strip_source "${file}"
  } > "${target}"
  run_tidy "${target}"
done

# 3. Tests: one TU each, after the library declarations.
for file in "${PROGRAM_SOURCES[@]}"; do
  target="$(tu_path "${file}")"
  {
    echo '#include "library.hpp"'
    strip_source "${file}"
  } > "${target}"
  run_tidy "${target}"
done

if [[ "${status}" -ne 0 ]]; then
  exit 1
fi

TU_COUNT=$((1 + ${#ADAPTER_SOURCES[@]} + ${#PROGRAM_SOURCES[@]}))
echo "clang-tidy: linted ${#LINTED_SOURCES[@]} source files in ${TU_COUNT} translation units"
if (( ${#EXCLUDED_SOURCES[@]} > 0 )); then
  echo "clang-tidy: excluded ${#EXCLUDED_SOURCES[@]} tracked source files: ${EXCLUDED_SOURCES[*]}"
fi
if (( ! LINUX_ADAPTER_AVAILABLE )); then
  echo "clang-tidy: platform/linux.cpp excluded: X11/EGL/GLES headers not found under ${LINUX_INCLUDE}"
fi
echo "clang-tidy: ok"

