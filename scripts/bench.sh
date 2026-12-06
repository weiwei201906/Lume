#!/usr/bin/env bash
# Enforce the performance budgets from docs/architecture.md section 17.
#
# The budgets are release-build numbers, so the benchmark binaries enforce them
# only when built with NDEBUG. This script builds and runs them with the mcpp
# release profile; a plain `mcpp test` (dev profile) still runs the benchmarks
# but reports their values as unenforced measurements.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"

# The optional argument is an mcpp test name pattern; the default runs every
# benchmark binary.
mcpp test --profile release "${1:-test_bench}"
