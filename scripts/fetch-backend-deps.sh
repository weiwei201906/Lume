#!/usr/bin/env bash
# Fetch the pinned dependencies that Tgfx expects under
# thirdparty/tgfx/third_party. These are build-time dependencies, not Lume
# submodules, because they live inside the tgfx submodule worktree.
#
# Usage:
#   scripts/fetch-backend-deps.sh opengl
#   scripts/fetch-backend-deps.sh vulkan
#   scripts/fetch-backend-deps.sh d3d12
#   scripts/fetch-backend-deps.sh metal
#
# FreeType is fetched for every backend: Tgfx compiles its FreeType vector
# backend against third_party/freetype in its own tree, so Lume no longer
# carries a separate thirdparty/freetype submodule. The shader/SPIRV payloads
# are only needed by the non-OpenGL backends.
#
# The commit pins come from thirdparty/tgfx/DEPS. Set LUME_FORCE_DEPS=1 to
# replace an existing checkout.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BACKEND="${1:-${LUME_BACKEND:-opengl}}"
TGfx_THIRD_PARTY="${ROOT}/thirdparty/tgfx/third_party"

fetch_pinned() {
  local url="$1"
  local commit="$2"
  local dir="$3"
  if [[ -d "${dir}/.git" && "${LUME_FORCE_DEPS:-0}" != "1" ]]; then
    echo "using existing ${dir}"
    return
  fi
  rm -rf "${dir}"
  mkdir -p "${dir}"
  git -C "${dir}" init -q
  git -C "${dir}" remote add origin "${url}"
  git -C "${dir}" fetch -q --depth 1 origin "${commit}"
  git -C "${dir}" checkout -q --detach FETCH_HEAD
  echo "fetched ${url} @ ${commit}"
}

# Tgfx's DEPS pins FreeType 2.14.3 (0a0221a1), whose FreeType headers are clean
# under Apple Clang's -Werror; keep this in sync with thirdparty/tgfx/DEPS.
fetch_pinned https://github.com/freetype/freetype.git \
  0a0221a1347e2f1e07c395263540026e9a0aa7c7 "${TGfx_THIRD_PARTY}/freetype"

if [[ "${BACKEND}" == "opengl" || "${BACKEND}" == "auto" ]]; then
  echo "backend ${BACKEND} needs no shader payload"
  exit 0
fi

fetch_pinned https://github.com/KhronosGroup/SPIRV-Cross.git \
  ebe2aa0cd80f5eb5cd8a605da604cacf72205f3b "${TGfx_THIRD_PARTY}/SPIRV-Cross"
fetch_pinned https://github.com/google/shaderc.git \
  3362e24c42ab5bf7ad32c0fec64b0a0ddeb2fda1 "${TGfx_THIRD_PARTY}/shaderc"

if [[ "${BACKEND}" == "vulkan" ]]; then
  fetch_pinned https://github.com/KhronosGroup/Vulkan-Headers.git \
    b5c8f996196ba4aa6d8f97e52b5d3b6e70f7e4e2 "${TGfx_THIRD_PARTY}/Vulkan-Headers"
  fetch_pinned https://github.com/zeux/volk.git \
    0b17a763ba5643e32da1b2152f8140461b3b7345 "${TGfx_THIRD_PARTY}/volk"
  fetch_pinned https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git \
    1d8f600fd424278486eade7ed3e877c99f0846b1 "${TGfx_THIRD_PARTY}/VulkanMemoryAllocator"
fi

# Shaderc's own dependencies are pinned by its DEPS file. Clone the three that
# the library build needs; tests/examples are disabled.
SHADERC="${TGfx_THIRD_PARTY}/shaderc"
fetch_pinned https://github.com/KhronosGroup/glslang.git \
  697683e6b8871420d7d942b1a2fe233242ab5608 "${SHADERC}/third_party/glslang"
fetch_pinned https://github.com/KhronosGroup/SPIRV-Tools.git \
  a62abcb402009b9ca5975e6167c09f237f630e0e "${SHADERC}/third_party/spirv-tools"
fetch_pinned https://github.com/KhronosGroup/SPIRV-Headers.git \
  aa6cef192b8e693916eb713e7a9ccadf06062ceb "${SHADERC}/third_party/spirv-headers"

# glslang's install-export set references SPIRV-Tools-opt, which shaderc does
# not export when installation is skipped. Disable glslang's install rules.
GLSLANG_THIRD_PARTY="${SHADERC}/third_party/CMakeLists.txt"
if [[ -f "${GLSLANG_THIRD_PARTY}" ]]; then
  sed -i \
    -e 's/set(GLSLANG_ENABLE_INSTALL .*/set(GLSLANG_ENABLE_INSTALL OFF)/' \
    "${GLSLANG_THIRD_PARTY}"
fi

echo "backend payloads ready under ${TGfx_THIRD_PARTY}"
