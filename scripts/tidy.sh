#!/usr/bin/env bash
# Run clang-tidy over Lume.
#
# GCC 16 does not expose the standard-library BMI to clang-tidy, so this script
# builds a temporary header-only unity translation unit from the module
# sources, strips module/import directives, and lets clang-tidy analyze the
# same bodies with the .clang-tidy policy. The real module build remains the
# authority for module semantics.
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

strip_source() {
  sed -E \
    -e '/^[[:space:]]*module[[:space:]]*;/d' \
    -e '/^[[:space:]]*(export[[:space:]]+)?module[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e '/^[[:space:]]*export[[:space:]]+import[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e '/^[[:space:]]*import[[:space:]]+[A-Za-z0-9_.:]+[[:space:]]*;/d' \
    -e 's/^[[:space:]]*export[[:space:]]+//' \
    "$1"
}

MODULES=(
  src/core/types.cppm
  src/config/config.cppm
  src/foundation/task.cppm
  src/foundation/scheduler.cppm
  src/foundation/ring_queue.cppm
  src/foundation/semaphore.cppm
  src/render/render.cppm
  src/layout/layout.cppm
  src/text/font_metrics.cppm
  src/widget/widget.cppm
  src/widget/row.cppm
  src/widget/column.cppm
  src/widget/text.cppm
  src/widget/button.cppm
  src/widget/text_field.cppm
  src/widget/spacer.cppm
  src/widget/defaults.cppm
  src/animation/animation.cppm
  src/gesture/gesture.cppm
  src/engine/state.cppm
  src/embedder/embedder.cppm
  src/engine/render_thread.cppm
  src/app/app.cppm
)

IMPLEMENTATIONS=(
  src/config/config.cpp
  src/layout/layout.cpp
  src/text/font_metrics.cpp
  src/widget/widget.cpp
  src/widget/text.cpp
  src/widget/button.cpp
  src/widget/text_field.cpp
  src/widget/defaults.cpp
  src/animation/animation.cpp
  src/gesture/gesture.cpp
  src/engine/render_thread.cpp
  src/app/app.cpp
)

{
  echo '#pragma once'
  echo '#include "std.hpp"'
  for file in "${MODULES[@]}"; do
    echo "// ---- ${file} ----"
    strip_source "${file}"
  done
  for file in "${IMPLEMENTATIONS[@]}"; do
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
  -I"${ROOT}/thirdparty/_install/include"
  -I"${ROOT}/thirdparty/_build/gflags/include"
  -I"${ROOT}/thirdparty/gflags/src"
  -I"${ROOT}/thirdparty/glog/src"
  -I"${ROOT}/thirdparty/_build/glog"
  -I"${ROOT}/thirdparty/freetype/include"
  -I"${ROOT}/thirdparty/taitank/src"
  -DGLOG_USE_GLOG_EXPORT
  "${INCLUDES[@]}"
)

status=0
run_tidy() {
  local file="$1"
  echo "clang-tidy ${file}"
  if ! "${CLANG_TIDY}" --config-file="${ROOT}/.clang-tidy" "${file}" -- "${COMMON_ARGS[@]}" 2>&1; then
    status=1
  fi
}

run_tidy "${TIDY_DIR}/library.cpp"

for file in tests/*.cpp examples/*.cpp; do
  [[ -e "${file}" ]] || continue
  target="${TIDY_DIR}/$(basename "${file}" .cpp).cpp"
  {
    echo '#include "library.hpp"'
    strip_source "${file}"
  } > "${target}"
  run_tidy "${target}"
done

if [[ "${status}" -ne 0 ]]; then
  exit 1
fi

echo "clang-tidy: ok"

