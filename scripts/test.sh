#!/usr/bin/env bash
# Run the mcpp test binaries.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"
mcpp test "$@"
