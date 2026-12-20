#!/usr/bin/env bash
# Reject non-ASCII bytes in tracked source, build scripts, and documentation.
# The patterns cover the build program (*.mcpp) and the Python helpers (*.py)
# as well as C++/Objective-C++, shell, manifest, and CI files. The Chinese
# translation under docs/zh/ is intentionally excluded; all other docs and code
# remain ASCII-only.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

FILES="$(
  git ls-files --cached --others --exclude-standard \
    '*.cppm' '*.cpp' '*.h' '*.hpp' '*.mm' '*.m' '*.mcpp' '*.py' '*.sh' '*.toml' '*.md' '*.txt' \
    '*.yml' '*.yaml' ':!:thirdparty/*' ':!:LICENSE' ':!:docs/zh/*'
)"

FAILED=0
while IFS= read -r file; do
  [[ -z "${file}" ]] && continue
  if LC_ALL=C grep -n '[^ -~	]' "${file}" >/dev/null 2>&1; then
    echo "non-ASCII content in ${file}" >&2
    LC_ALL=C grep -n '[^ -~	]' "${file}" >&2 || true
    FAILED=1
  fi
done <<< "${FILES}"

if [[ "${FAILED}" -ne 0 ]]; then
  exit 1
fi

echo "ascii check: ok"
