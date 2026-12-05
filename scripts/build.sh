#!/usr/bin/env bash
# Build Lume with mcpp.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "${ROOT}"
mcpp build "$@"
