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
#
# Execution:
#
#   Translation units run through a bounded worker pool. Each worker writes its
#   full clang-tidy output to .tidy/logs/<tu>.log; once every TU has finished,
#   the logs are replayed in discovery order. A failing TU never stops the
#   other TUs from running, and the script exits non-zero if any TU failed.
#   Thirdparty include directories are marked -isystem and clang-tidy runs with
#   --quiet, which drops only the "warnings generated"/"Suppressed" statistics
#   and keeps the diagnostics themselves.
#
# Environment:
#
#   LUME_TIDY_JOBS  worker count. Defaults to the available CPUs, capped at 4
#                   when CI is set and at 8 otherwise. Set it to 1 to run
#                   translation units serially. Any positive integer is honored.
#   LUME_TIDY_ONLY  optional comma/space separated filters selecting a subset
#                   of translation units for local iteration. CI never sets it;
#                   a subset run is labelled as such and never claims full
#                   coverage. Unset means every translation unit runs.
#   LUME_TIDY_DIR   scratch directory (default: .tidy). Override it to run two
#                   local tidy sessions side by side; CI uses the default.
#   LUME_TIDY_SHARD optional "<index>/<total>" (zero-based) selecting one
#                   deterministic shard of translation units, for parallel CI
#                   jobs. Each shard still builds the shared library header and
#                   reports its own subset; the union of all shards covers every
#                   TU. Unset means no sharding.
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

# --- Worker pool configuration ----------------------------------------------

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

AVAILABLE_CPUS="$(detect_cpus)"
DEFAULT_JOB_CAP=8
if [[ -n "${CI:-}" ]]; then
  # GitHub's ubuntu-latest runners have 4 vCPUs; each clang-tidy process parses
  # the full generated library.hpp, so more workers than cores only thrash.
  DEFAULT_JOB_CAP=4
fi
if [[ -n "${LUME_TIDY_JOBS:-}" ]]; then
  TIDY_JOBS="${LUME_TIDY_JOBS}"
  if [[ ! "${TIDY_JOBS}" =~ ^[1-9][0-9]*$ ]]; then
    echo "tidy: LUME_TIDY_JOBS must be a positive integer, got '${LUME_TIDY_JOBS}'" >&2
    exit 1
  fi
else
  TIDY_JOBS="${AVAILABLE_CPUS}"
  if (( TIDY_JOBS > DEFAULT_JOB_CAP )); then
    TIDY_JOBS="${DEFAULT_JOB_CAP}"
  fi
fi

TIDY_DIR="${LUME_TIDY_DIR:-${ROOT}/.tidy}"
if [[ -z "${TIDY_DIR}" || "${TIDY_DIR}" == "/" || "${TIDY_DIR}" == "${ROOT}" ]]; then
  echo "tidy: refusing to use '${TIDY_DIR}' as the scratch directory" >&2
  exit 1
fi
rm -rf "${TIDY_DIR}"
mkdir -p "${TIDY_DIR}"

cat > "${TIDY_DIR}/std.hpp" <<'EOF'
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <charconv>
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
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <limits>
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
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
EOF

# mcpplibs.cmdline is an external module resolved by mcpp. clang-tidy does not
# build module BMIs, the tidy job has no mcpp package checkout, and
# strip_source removes `import mcpplibs.cmdline;` from src/config/config.cpp.
# Provide the small declaration surface that file uses so the unity TU
# type-checks; the mcpp build remains the authority for the real API.
cat > "${TIDY_DIR}/cmdline.hpp" <<'EOF'
#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace mcpplibs::cmdline {

struct ParsedArgs {
  [[nodiscard]] std::optional<std::string> value(std::string_view name) const;
};

class OptBuilder {
 public:
  OptBuilder& takes_value(bool takes = true);
  OptBuilder& value_name(std::string_view value_name);
  OptBuilder& help(std::string_view help);
};

class App {
 public:
  explicit App(std::string_view name);
  App& version(std::string_view version);
  App& description(std::string_view description);
  OptBuilder option(std::string_view name);
  template <typename Fn>
  App& action(Fn&& fn) {
    const ParsedArgs args;
    (void)fn(args);
    return *this;
  }
  [[nodiscard]] int run(int argc, char* argv[]) const;
};

}  // namespace mcpplibs::cmdline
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
  echo '#include "cmdline.hpp"'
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
  # Thirdparty headers are not part of the linted surface: mark them as system
  # headers so their own warnings never reach the report. Project headers keep
  # -I above so quoted includes still resolve to the repository first.
  -isystem "${ROOT}/thirdparty/_install/include"
  -isystem "${ROOT}/thirdparty/tgfx/include"
  -isystem "${ROOT}/thirdparty/glog/src"
  -isystem "${ROOT}/thirdparty/_build/glog"
  -isystem "${ROOT}/thirdparty/freetype/include"
  -isystem "${ROOT}/thirdparty/taitank/src"
  -DGLOG_USE_GLOG_EXPORT
  "${PROJECT_INCLUDE_ARGS[@]}"
  "${INCLUDES[@]}"
  "${LINUX_INCLUDE_ARGS[@]}"
)

# --- Translation units ------------------------------------------------------

TASK_TARGETS=()
TASK_NAMES=()
TASK_MATCH=()
add_task() {
  TASK_TARGETS+=("$1")
  TASK_NAMES+=("$2")
  TASK_MATCH+=("$3")
}

# 1. Library sources: one unity TU, in interface dependency order.
add_task "${TIDY_DIR}/library.cpp" library "library"

# 2. Portable native adapters: one TU each, after the std declarations.
for file in "${ADAPTER_SOURCES[@]}"; do
  target="$(tu_path "${file}")"
  {
    echo '#include "std.hpp"'
    strip_source "${file}"
  } > "${target}"
  name="${target##*/}"
  add_task "${target}" "${name%.cpp}" "${target} ${file}"
done

# 3. Tests: one TU each, after the library declarations.
for file in "${PROGRAM_SOURCES[@]}"; do
  target="$(tu_path "${file}")"
  {
    echo '#include "library.hpp"'
    strip_source "${file}"
  } > "${target}"
  name="${target##*/}"
  add_task "${target}" "${name%.cpp}" "${target} ${file}"
done

TU_COUNT=${#TASK_TARGETS[@]}
SELECTED=()
SUBSET=0
if [[ -n "${LUME_TIDY_ONLY:-}" ]]; then
  SUBSET=1
  FILTERS=()
  read -r -a RAW_FILTERS <<< "${LUME_TIDY_ONLY//,/ }"
  for filter in "${RAW_FILTERS[@]}"; do
    [[ -n "${filter}" ]] && FILTERS+=("${filter}")
  done
  for (( i = 0; i < TU_COUNT; i++ )); do
    for filter in "${FILTERS[@]}"; do
      if [[ "${TASK_MATCH[$i]}" == *"${filter}"* ]]; then
        SELECTED+=("${i}")
        break
      fi
    done
  done
  if (( ${#SELECTED[@]} == 0 )); then
    echo "tidy: LUME_TIDY_ONLY='${LUME_TIDY_ONLY}' matched no translation units" >&2
    exit 1
  fi
else
  for (( i = 0; i < TU_COUNT; i++ )); do
    SELECTED+=("${i}")
  done
fi
RUN_COUNT=${#SELECTED[@]}

SHARD_LABEL=""
if [[ -n "${LUME_TIDY_SHARD:-}" ]]; then
  if [[ ! "${LUME_TIDY_SHARD}" =~ ^([0-9]+)/([1-9][0-9]*)$ ]]; then
    echo "tidy: LUME_TIDY_SHARD must look like <index>/<total>, got '${LUME_TIDY_SHARD}'" >&2
    exit 1
  fi
  shard_index="${BASH_REMATCH[1]}"
  shard_total="${BASH_REMATCH[2]}"
  if (( shard_index >= shard_total )); then
    echo "tidy: LUME_TIDY_SHARD index ${shard_index} is outside 0..$((shard_total - 1))" >&2
    exit 1
  fi
  SHARDED_SELECTED=()
  position=0
  for index in "${SELECTED[@]}"; do
    if (( position % shard_total == shard_index )); then
      SHARDED_SELECTED+=("${index}")
    fi
    position=$((position + 1))
  done
  SELECTED=("${SHARDED_SELECTED[@]}")
  RUN_COUNT=${#SELECTED[@]}
  SHARD_LABEL="shard ${shard_index}/${shard_total}: "
fi

# --- Worker pool ------------------------------------------------------------

LOG_DIR="${TIDY_DIR}/logs"
RESULT_DIR="${TIDY_DIR}/results"
mkdir -p "${LOG_DIR}" "${RESULT_DIR}"

# Milliseconds since the epoch. GNU date supports %N everywhere this script
# runs (Linux and MSYS2/Git Bash); fall back to whole seconds otherwise.
now_ms() {
  local ns
  ns="$(date +%s%N 2>/dev/null || true)"
  if [[ "${ns}" =~ ^[0-9]+$ ]]; then
    printf '%s' "$(( ns / 1000000 ))"
  else
    printf '%s' "$(( SECONDS * 1000 ))"
  fi
}

format_seconds() {
  local ms="$1"
  printf '%d.%d' "$(( ms / 1000 ))" "$(( (ms % 1000) / 100 ))"
}

run_task() {
  local index="$1"
  local target="${TASK_TARGETS[$index]}"
  local name="${TASK_NAMES[$index]}"
  local log="${LOG_DIR}/${name}.log"
  local result="${RESULT_DIR}/${name}.result"
  local started elapsed status=0
  started="$(now_ms)"
  "${CLANG_TIDY}" --quiet --config-file="${ROOT}/.clang-tidy" "${target}" \
    -- "${COMMON_ARGS[@]}" >"${log}" 2>&1 || status=$?
  elapsed=$(( $(now_ms) - started ))
  printf '%s\t%s\t%s\n' "${name}" "${status}" "${elapsed}" > "${result}"
}

if (( TIDY_JOBS > 1 )) &&
  (( BASH_VERSINFO[0] < 4 || (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] < 3) )); then
  echo "tidy: bash ${BASH_VERSION} has no 'wait -n'; falling back to serial execution" >&2
  TIDY_JOBS=1
fi

if (( SUBSET )); then
  echo "clang-tidy: subset run: ${RUN_COUNT} of ${TU_COUNT} translation units matched LUME_TIDY_ONLY='${LUME_TIDY_ONLY}'"
fi
echo "clang-tidy: ${SHARD_LABEL}running ${RUN_COUNT} translation units with ${TIDY_JOBS} worker(s) (available CPUs: ${AVAILABLE_CPUS})"

wall_start="$(now_ms)"
if (( TIDY_JOBS == 1 )); then
  for index in "${SELECTED[@]}"; do
    run_task "${index}"
  done
else
  running=0
  for index in "${SELECTED[@]}"; do
    while (( running >= TIDY_JOBS )); do
      wait -n || true
      running=$(( running - 1 ))
    done
    run_task "${index}" &
    running=$(( running + 1 ))
  done
  while (( running > 0 )); do
    wait -n || true
    running=$(( running - 1 ))
  done
fi
wall_ms=$(( $(now_ms) - wall_start ))

# Every TU has finished now: replay the captured logs in discovery order so
# the output (and any diagnostic) is complete and ordered deterministically.
FAILED_NAMES=()
TOTAL_MS=0
for index in "${SELECTED[@]}"; do
  target="${TASK_TARGETS[$index]}"
  name="${TASK_NAMES[$index]}"
  log="${LOG_DIR}/${name}.log"
  result="${RESULT_DIR}/${name}.result"
  status=1
  elapsed_ms=0
  if [[ -f "${result}" ]]; then
    IFS=$'\t' read -r _ status elapsed_ms < "${result}" || true
  fi
  if [[ ! "${status}" =~ ^[0-9]+$ ]]; then
    status=1
  fi
  if [[ ! "${elapsed_ms}" =~ ^[0-9]+$ ]]; then
    elapsed_ms=0
  fi
  TOTAL_MS=$(( TOTAL_MS + elapsed_ms ))
  if (( status == 0 )); then
    echo "clang-tidy ${target} ($(format_seconds "${elapsed_ms}")s)"
  else
    echo "clang-tidy ${target} ($(format_seconds "${elapsed_ms}")s, exit ${status})"
    FAILED_NAMES+=("${name}")
  fi
  if [[ -f "${log}" ]]; then
    cat "${log}"
  elif (( status != 0 )); then
    echo "tidy: no log captured for ${name}" >&2
  fi
done

echo "clang-tidy: ${SHARD_LABEL}${RUN_COUNT} translation units in $(format_seconds "${wall_ms}")s wall with ${TIDY_JOBS} worker(s); sum of TU durations $(format_seconds "${TOTAL_MS}")s"
echo "clang-tidy: per-TU logs: ${LOG_DIR#"${ROOT}/"}/<translation-unit>.log"
if (( ${#FAILED_NAMES[@]} > 0 )); then
  echo "clang-tidy: failed ${#FAILED_NAMES[@]} translation unit(s): ${FAILED_NAMES[*]}" >&2
fi

if (( SUBSET )); then
  echo "clang-tidy: subset: linted ${RUN_COUNT} of ${TU_COUNT} translation units; a full run covers ${#LINTED_SOURCES[@]} source files"
else
  echo "clang-tidy: ${SHARD_LABEL}linted ${#LINTED_SOURCES[@]} source files in ${TU_COUNT} translation units"
if [[ -n "${SHARD_LABEL}" ]]; then
  echo "clang-tidy: ${SHARD_LABEL}ran ${RUN_COUNT} of ${TU_COUNT} translation units; combine all shards for full coverage"
fi
fi
if (( ${#EXCLUDED_SOURCES[@]} > 0 )); then
  echo "clang-tidy: excluded ${#EXCLUDED_SOURCES[@]} tracked source files: ${EXCLUDED_SOURCES[*]}"
fi
if (( ! LINUX_ADAPTER_AVAILABLE )); then
  echo "clang-tidy: platform/linux.cpp excluded: X11/EGL/GLES headers not found under ${LINUX_INCLUDE}"
fi
if (( ${#FAILED_NAMES[@]} > 0 )); then
  exit 1
fi
if (( SUBSET )); then
  echo "clang-tidy: ok (subset)"
else
  echo "clang-tidy: ok"
fi
