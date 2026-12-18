#!/usr/bin/env bash
# Format or check formatting of tracked C++ sources.
#
# The set includes the build program (build.mcpp) and the Objective-C++
# platform adapter (platform/macos.mm), so new source kinds cannot bypass the
# style gate. thirdparty is vendored and excluded.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

CLANG_FORMAT="${CLANG_FORMAT:-$(command -v clang-format || true)}"
if [[ -z "${CLANG_FORMAT}" ]]; then
  echo "clang-format not found; set CLANG_FORMAT" >&2
  exit 1
fi

FILES="$(git ls-files '*.cppm' '*.cpp' '*.h' '*.hpp' '*.mm' '*.mcpp' ':!:thirdparty/*')"
MODE="${1:-format}"

if [[ "${MODE}" == "--check" ]]; then
  "${CLANG_FORMAT}" --dry-run --Werror --style=file ${FILES}
  echo "format check: ok"
else
  "${CLANG_FORMAT}" -i --style=file ${FILES}
  echo "format: ok"
fi
