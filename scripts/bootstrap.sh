#!/usr/bin/env bash
# Initialize the thirdparty submodules at their pinned revisions.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

git -C "${ROOT}" submodule sync --recursive
git -C "${ROOT}" submodule update --init --recursive

echo "thirdparty submodules are ready"
