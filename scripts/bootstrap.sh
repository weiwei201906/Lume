#!/usr/bin/env bash
# Initialize the thirdparty submodules at their pinned revisions.
#
# Clone/fetch failures are usually transient (GitHub rate limits, dropped
# connections), so sync+update is retried three times with a growing backoff
# before failing. CI and CD call this script instead of repeating the loop, and
# contributors run the same path locally.
#
# Environment:
#   LUME_BOOTSTRAP_JOBS  parallel submodule checkout jobs (default: 4).
#   LUME_BOOTSTRAP_ATTEMPTS  retry attempts (default: 3).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JOBS="${LUME_BOOTSTRAP_JOBS:-4}"
ATTEMPTS="${LUME_BOOTSTRAP_ATTEMPTS:-3}"

if [[ ! "${JOBS}" =~ ^[1-9][0-9]*$ || ! "${ATTEMPTS}" =~ ^[1-9][0-9]*$ ]]; then
  echo "bootstrap: LUME_BOOTSTRAP_JOBS and LUME_BOOTSTRAP_ATTEMPTS must be positive integers" >&2
  exit 1
fi

for (( attempt = 1; attempt <= ATTEMPTS; attempt++ )); do
  if git -C "${ROOT}" submodule sync --recursive &&
    git -C "${ROOT}" submodule update --init --recursive --jobs "${JOBS}"; then
    echo "thirdparty submodules are ready"
    exit 0
  fi
  if (( attempt < ATTEMPTS )); then
    delay=$(( attempt * 10 ))
    echo "bootstrap: submodule update failed (attempt ${attempt}/${ATTEMPTS}); retrying in ${delay}s" >&2
    sleep "${delay}"
  fi
done

echo "bootstrap: submodule update failed after ${ATTEMPTS} attempts" >&2
exit 1
