#!/usr/bin/env bash
# Build the release archive set from one source archive and four native payloads.
#
# Outputs (target/dist):
#   weiwei201906.lume-<version>.tar.gz                  default combined OpenGL
#   weiwei201906.lume-<version>-linux-x64-gl.tar.gz
#   weiwei201906.lume-<version>-windows-x64-gl.tar.gz
#   weiwei201906.lume-<version>-windows-x64-vulkan.tar.gz
#   weiwei201906.lume-<version>-windows-x64-d3d12.tar.gz
#   weiwei201906.lume.lua                             Form A descriptor (default archive)
#   release-matrix.json
#   SHA256SUMS
#
# The default archive keeps the backward-compatible mcpp package layout: the
# Linux OpenGL tree is thirdparty/_install and the Windows OpenGL tree is
# thirdparty/_install-windows. Every per-variant archive carries exactly one
# native tree at thirdparty/_install, so build.mcpp selects it on either
# platform (it falls back to _install when _install-windows is absent) and never
# sees another backend's tree. The Linux OpenGL tree is augmented with the
# host's X11/EGL development files exactly like scripts/package-release.sh.
#
# Payload inputs (all required; install trees built by scripts/build-thirdparty.sh):
#   LUME_PAYLOAD_LINUX_GL        Linux x64 OpenGL/EGL (default thirdparty/_install)
#   LUME_PAYLOAD_WINDOWS_GL      Windows x64 OpenGL/WGL (default thirdparty/_install-windows)
#   LUME_PAYLOAD_WINDOWS_VULKAN  Windows x64 Vulkan (default thirdparty/_install-vulkan)
#   LUME_PAYLOAD_WINDOWS_D3D12   Windows x64 D3D12 (default thirdparty/_install-d3d12)
#
# VERSION is optional and must match mcpp.toml when set. PYTHON defaults to
# python3 and must be Python 3.11+ with tomllib.
#
# The run is fail-closed: it requires a clean working tree (the source archive
# is git archive HEAD), removes stale outputs for this version, validates every
# payload marker and required archive before repacking, builds every archive in
# a staging directory, verifies the descriptor digest, the manifest, and
# SHA256SUMS, and only then moves the complete set into target/dist. Tar
# metadata is fixed to the release commit so repeated runs on the same commit
# produce the same archive bytes.
set -euo pipefail
export LC_ALL=C

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PYTHON="${PYTHON:-python3}"
if ! "$PYTHON" -c 'import tomllib' >/dev/null 2>&1; then
  if command -v python >/dev/null 2>&1 && python -c 'import tomllib' >/dev/null 2>&1; then
    PYTHON=python
  else
    echo "release matrix packaging needs Python 3.11+ with tomllib; set PYTHON" >&2
    exit 1
  fi
fi
export PYTHON

if [[ -n "$(git status --porcelain)" ]]; then
  echo "release matrix packaging needs a clean working tree: the source archive is git archive HEAD" >&2
  git status --short >&2
  exit 1
fi

MANIFEST_VERSION="$("$PYTHON" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
VERSION="${VERSION:-$MANIFEST_VERSION}"
if [[ "$VERSION" != "$MANIFEST_VERSION" ]]; then
  echo "VERSION=${VERSION} does not match the mcpp.toml version ${MANIFEST_VERSION}" >&2
  exit 1
fi
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  echo "unexpected release version: ${VERSION}" >&2
  exit 1
fi

COMMIT="$(git rev-parse HEAD)"
if [[ ! "$COMMIT" =~ ^[0-9a-f]{40}$ ]]; then
  echo "could not resolve the release commit" >&2
  exit 1
fi
COMMIT_EPOCH="$(git show -s --format=%ct HEAD)"
if [[ ! "$COMMIT_EPOCH" =~ ^[0-9]+$ ]]; then
  echo "could not resolve the release commit timestamp" >&2
  exit 1
fi

DIST_DIR="$ROOT/target/dist"
DEFAULT_ARCHIVE="weiwei201906.lume-${VERSION}.tar.gz"
VARIANT_ARCHIVES=(
  "weiwei201906.lume-${VERSION}-linux-x64-gl.tar.gz"
  "weiwei201906.lume-${VERSION}-windows-x64-gl.tar.gz"
  "weiwei201906.lume-${VERSION}-windows-x64-vulkan.tar.gz"
  "weiwei201906.lume-${VERSION}-windows-x64-d3d12.tar.gz"
)
EXPECTED_OUTPUTS=(
  "$DEFAULT_ARCHIVE"
  "${VARIANT_ARCHIVES[@]}"
  "weiwei201906.lume.lua"
  "release-matrix.json"
  "SHA256SUMS"
)
mkdir -p "$DIST_DIR"

# Remove stale outputs for this version before validating payloads or building
# anything, so a failed run can never leave a previous run's asset set behind as
# publish input.
shopt -s nullglob
STALE=(
  "$DIST_DIR/lume-${VERSION}.tar.gz"
  "$DIST_DIR/$DEFAULT_ARCHIVE"
  "$DIST_DIR/weiwei201906.lume-${VERSION}-"*.tar.gz
  "$DIST_DIR/weiwei201906.lume.lua"
  "$DIST_DIR/release-matrix.json"
  "$DIST_DIR/SHA256SUMS"
)
shopt -u nullglob
if (( ${#STALE[@]} > 0 )); then
  rm -f "${STALE[@]}"
fi

resolve_dir() {
  local label="$1" path="$2"
  if [[ ! -d "$path" ]]; then
    echo "missing ${label} payload directory: ${path}" >&2
    exit 1
  fi
  ( cd "$path" && pwd -P )
}

LINUX_GL="$(resolve_dir "linux-x64-gl" "${LUME_PAYLOAD_LINUX_GL:-$ROOT/thirdparty/_install}")"
WINDOWS_GL="$(resolve_dir "windows-x64-gl" "${LUME_PAYLOAD_WINDOWS_GL:-$ROOT/thirdparty/_install-windows}")"
WINDOWS_VULKAN="$(resolve_dir "windows-x64-vulkan" "${LUME_PAYLOAD_WINDOWS_VULKAN:-$ROOT/thirdparty/_install-vulkan}")"
WINDOWS_D3D12="$(resolve_dir "windows-x64-d3d12" "${LUME_PAYLOAD_WINDOWS_D3D12:-$ROOT/thirdparty/_install-d3d12}")"

validate_marker() {
  local label="$1" dir="$2" expected_platform="$3" expected_backend="$4"
  local file="$dir/lume_backend.txt"
  local line="" key="" value="" platform="" backend=""
  local -a lines=()
  if [[ ! -f "$file" ]]; then
    echo "${label} has no lume_backend.txt: ${dir}" >&2
    exit 1
  fi
  while IFS= read -r line || [[ -n "$line" ]]; do
    line="${line%$'\r'}"
    line="${line#"${line%%[![:space:]]*}"}"
    line="${line%"${line##*[![:space:]]}"}"
    [[ -n "$line" ]] && lines+=("$line")
  done < "$file"
  if (( ${#lines[@]} == 1 )) && [[ "${lines[0]}" != *=* ]]; then
    # Legacy single-line marker: backend name only.
    backend="${lines[0]}"
  elif (( ${#lines[@]} == 2 )); then
    for line in "${lines[@]}"; do
      if [[ "$line" != *=* ]]; then
        echo "${label}: invalid keyed marker line '${line}' in ${file}" >&2
        exit 1
      fi
      key="${line%%=*}"
      value="${line#*=}"
      case "$key" in
        platform) platform="$value" ;;
        backend) backend="$value" ;;
        *)
          echo "${label}: unknown marker key '${key}' in ${file}" >&2
          exit 1
          ;;
      esac
    done
    if [[ -z "$platform" || -z "$backend" ]]; then
      echo "${label}: keyed marker needs both platform= and backend= in ${file}" >&2
      exit 1
    fi
  else
    echo "${label}: marker must be two keyed lines or one legacy backend name: ${file}" >&2
    exit 1
  fi
  if [[ -n "$platform" && "$platform" != "$expected_platform" ]]; then
    echo "${label}: marker platform '${platform}' does not match expected '${expected_platform}': ${file}" >&2
    exit 1
  fi
  if [[ "$backend" != "$expected_backend" ]]; then
    echo "${label}: marker backend '${backend}' does not match expected '${expected_backend}': ${file}" >&2
    exit 1
  fi
  if [[ -n "$platform" ]]; then
    echo "platform=${platform};backend=${backend}"
  else
    echo "legacy-backend=${backend}"
  fi
}

validate_payload() {
  local variant="$1" dir="$2" backend="$3"
  local expected_platform="linux" marker="" rel=""
  if [[ "$variant" == windows-* ]]; then
    expected_platform="windows"
  fi
  if [[ ! -f "$dir/lume_backend.txt" ]]; then
    echo "payload ${variant} has no lume_backend.txt: ${dir}" >&2
    exit 1
  fi
  marker="$(validate_marker "payload ${variant}" "$dir" "$expected_platform" "$backend")"
  local required=("lib/tgfx.a")
  if [[ "$backend" != "opengl" ]]; then
    required+=(
      "lib/libshaderc_combined.a"
      "lib/libspirv-cross-core.a"
      "lib/libspirv-cross-glsl.a"
      "lib/libspirv-cross-hlsl.a"
      "lib/libspirv-cross-msl.a"
      "lib/libspirv-cross-cpp.a"
      "lib/libspirv-cross-reflect.a"
    )
  fi
  for rel in "${required[@]}"; do
    if [[ ! -f "$dir/$rel" ]]; then
      echo "payload ${variant} is missing ${rel}: ${dir}" >&2
      exit 1
    fi
  done
  if [[ ! -d "$dir/include" ]]; then
    echo "payload ${variant} is missing include/: ${dir}" >&2
    exit 1
  fi
  echo "payload ${variant}: ${dir} (marker=${marker})"
}

validate_payload "linux-x64-gl" "$LINUX_GL" "opengl"
validate_payload "windows-x64-gl" "$WINDOWS_GL" "opengl"
validate_payload "windows-x64-vulkan" "$WINDOWS_VULKAN" "vulkan"
validate_payload "windows-x64-d3d12" "$WINDOWS_D3D12" "d3d12"

sha256_file() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | awk '{print $1}'
  else
    "$PYTHON" -c 'import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "$1"
  fi
}

verify_checksums() {
  local dir="$1" rel="$2"
  if command -v sha256sum >/dev/null 2>&1; then
    ( cd "$dir" && sha256sum -c SHA256SUMS )
  else
    "$PYTHON" - "$rel" <<'PY'
import hashlib
import pathlib
import sys

stage = pathlib.Path(sys.argv[1])
for line in (stage / "SHA256SUMS").read_text(encoding="utf-8").splitlines():
    digest, name = line.split("  ", 1)
    actual = hashlib.sha256((stage / name).read_bytes()).hexdigest()
    if actual != digest:
        raise SystemExit(f"{name}: FAILED")
    print(f"{name}: OK")
PY
  fi
}

TMP="$(mktemp -d "$ROOT/target/lume-matrix.XXXXXX")"
SOURCE=""
cleanup() {
  local rc=$?
  rm -rf "$TMP"
  if (( rc != 0 )) && [[ -n "$SOURCE" ]]; then
    rm -f "$SOURCE"
  fi
}
trap cleanup EXIT

STAGE_OUT="$TMP/out"
mkdir -p "$STAGE_OUT"
STAGE_REL="${STAGE_OUT#"$ROOT"/}"
if [[ "$STAGE_REL" == "$STAGE_OUT" ]]; then
  echo "staging directory is outside the repository: ${STAGE_OUT}" >&2
  exit 1
fi

echo "== release matrix: source archive =="
if ! ./scripts/make-source-archive.sh; then
  echo "source archive creation failed; refusing to package" >&2
  exit 1
fi
SOURCE="$DIST_DIR/lume-${VERSION}.tar.gz"
if [[ ! -s "$SOURCE" ]]; then
  echo "source archive was not created: ${SOURCE}" >&2
  exit 1
fi
ROOT_NAME="weiwei201906.lume-${VERSION}"
LISTING="$(tar -tzf "$SOURCE")"
if printf '%s\n' "$LISTING" | grep -Fv "${ROOT_NAME}/" >/dev/null; then
  echo "source archive contains entries outside ${ROOT_NAME}/" >&2
  exit 1
fi
if ! printf '%s\n' "$LISTING" | grep -Fq "${ROOT_NAME}/mcpp.toml"; then
  echo "source archive does not contain ${ROOT_NAME}/mcpp.toml" >&2
  exit 1
fi

SOURCE_TREE="$TMP/source"
PACKAGE_ROOT="$SOURCE_TREE/$ROOT_NAME"
mkdir -p "$SOURCE_TREE"
tar -xzf "$SOURCE" -C "$SOURCE_TREE"
if [[ ! -d "$PACKAGE_ROOT" ]]; then
  echo "source archive did not extract ${ROOT_NAME}/" >&2
  exit 1
fi

# Add the Taitank subtree once to the base package tree. git archive records the
# submodule as an empty directory, so remove that placeholder before copying;
# this also keeps the submodule's .git pointer out of the release archive.
if [[ ! -f "$ROOT/thirdparty/taitank/src/taitank.h" ]]; then
  echo "thirdparty/taitank/src/taitank.h is missing; run scripts/bootstrap.sh first" >&2
  exit 1
fi
rm -rf "$PACKAGE_ROOT/thirdparty/taitank" "$PACKAGE_ROOT/taitank-src"
mkdir -p "$PACKAGE_ROOT/thirdparty"
cp -a "$ROOT/thirdparty/taitank" "$PACKAGE_ROOT/thirdparty/taitank"
rm -rf "$PACKAGE_ROOT/thirdparty/taitank/.git"
cp -a "$ROOT/thirdparty/taitank/src" "$PACKAGE_ROOT/taitank-src"

# A clean Linux consumer needs X11/EGL/GLES development files too. Copy them
# into the packaged Linux install tree so no system -dev packages are required,
# matching scripts/package-release.sh. The payload directories themselves are
# never modified.
augment_linux_payload() {
  local install="$1" include="" libdir="" pattern="" library=""
  if [[ "$(uname -s)" != "Linux" ]]; then
    return 0
  fi
  for include in X11 GL EGL GLES2 GLES3 KHR; do
    if [[ -d "/usr/include/${include}" ]]; then
      rm -rf "${install}/include/${include}"
      cp -a "/usr/include/${include}" "${install}/include/${include}"
    fi
  done
  for libdir in /usr/lib/x86_64-linux-gnu /usr/lib/aarch64-linux-gnu /usr/lib64 /usr/lib; do
    if [[ ! -d "$libdir" ]]; then
      continue
    fi
    for pattern in 'libX11.so*' 'libXext.so*' 'libEGL.so*' 'libGLESv2.so*' 'libGL.so*' \
                   'libcrypto.so*'; do
      for library in "$libdir"/$pattern; do
        if [[ -e "$library" || -L "$library" ]]; then
          cp -a "$library" "${install}/lib/"
        fi
      done
    done
  done
  if [[ ! -f "${install}/lib/libX11.so" ]]; then
    echo "Linux payload augmentation did not provide libX11.so under ${install}/lib" >&2
    exit 1
  fi
}

validate_package_tree() {
  local label="$1" tree="$2" backend="$3" with_windows_gl="$4" linux_payload="$5"
  local install="$tree/thirdparty/_install"
  local expected_platform="linux" marker="" wmarker="" rel=""
  if [[ "$label" == windows-* ]]; then
    expected_platform="windows"
  fi
  local installs=()
  if [[ ! -f "$install/lib/tgfx.a" || ! -d "$install/include" || ! -f "$install/lume_backend.txt" ]]; then
    echo "packaged ${label} archive is missing its thirdparty/_install payload" >&2
    exit 1
  fi
  marker="$(validate_marker "packaged ${label}" "$install" "$expected_platform" "$backend")"
  if [[ "$backend" != "opengl" ]]; then
    for rel in libshaderc_combined.a libspirv-cross-core.a libspirv-cross-glsl.a \
               libspirv-cross-hlsl.a libspirv-cross-msl.a libspirv-cross-cpp.a \
               libspirv-cross-reflect.a; do
      if [[ ! -f "$install/lib/$rel" ]]; then
        echo "packaged ${label} archive is missing thirdparty/_install/lib/${rel}" >&2
        exit 1
      fi
    done
  fi
  if ! [[ -f "$tree/taitank-src/taitank.h" && -f "$tree/thirdparty/taitank/src/taitank.h" ]]; then
    echo "packaged ${label} archive is missing Taitank sources" >&2
    exit 1
  fi
  if [[ -e "$tree/thirdparty/taitank/.git" ]]; then
    echo "packaged ${label} archive must not contain thirdparty/taitank/.git" >&2
    exit 1
  fi
  if [[ "$linux_payload" == "yes" && "$(uname -s)" == "Linux" && ! -f "$install/lib/libX11.so" ]]; then
    echo "packaged ${label} archive is missing the Linux X11 development payload" >&2
    exit 1
  fi

  mapfile -t installs < <(find "$tree/thirdparty" -mindepth 1 -maxdepth 1 -type d -name '_install*' -print | sort)
  if [[ "$with_windows_gl" == "yes" ]]; then
    if (( ${#installs[@]} != 2 )) || [[ "${installs[0]}" != "$tree/thirdparty/_install" ]] ||
       [[ "${installs[1]}" != "$tree/thirdparty/_install-windows" ]]; then
      echo "packaged ${label} archive must contain exactly _install and _install-windows" >&2
      printf '  %s\n' "${installs[@]}" >&2
      exit 1
    fi
    if [[ ! -f "$tree/thirdparty/_install-windows/lib/tgfx.a" ||
          ! -f "$tree/thirdparty/_install-windows/lume_backend.txt" ]]; then
      echo "packaged ${label} archive is missing its thirdparty/_install-windows payload" >&2
      exit 1
    fi
    wmarker="$(validate_marker "packaged ${label} Windows" "$tree/thirdparty/_install-windows" "windows" "opengl")"
  else
    if (( ${#installs[@]} != 1 )) || [[ "${installs[0]}" != "$tree/thirdparty/_install" ]]; then
      echo "packaged ${label} archive must contain exactly one payload at thirdparty/_install" >&2
      printf '  %s\n' "${installs[@]}" >&2
      exit 1
    fi
  fi
  echo "validated ${label}: marker=${marker}, payloads=${#installs[@]}"
}

make_archive() {
  local tree="$1" output="$2"
  local root_name=""
  root_name="$(basename "$tree")"
  tar --sort=name --mtime="@${COMMIT_EPOCH}" --owner=0 --group=0 --numeric-owner \
    --format=gnu -C "$(dirname "$tree")" -cf - "$root_name" | gzip -n -9 > "$output"
  if [[ ! -s "$output" ]]; then
    echo "failed to create archive: ${output}" >&2
    exit 1
  fi
}

build_default() {
  local tree="$TMP/package-default/$ROOT_NAME"
  mkdir -p "$TMP/package-default"
  cp -a "$PACKAGE_ROOT" "$tree"
  rm -rf "$tree/thirdparty/_install" "$tree/thirdparty/_install-windows"
  cp -a "$LINUX_GL" "$tree/thirdparty/_install"
  cp -a "$WINDOWS_GL" "$tree/thirdparty/_install-windows"
  augment_linux_payload "$tree/thirdparty/_install"
  validate_package_tree "default" "$tree" "opengl" "yes" "yes"
  make_archive "$tree" "$STAGE_OUT/$DEFAULT_ARCHIVE"
  echo "wrote ${DEFAULT_ARCHIVE}"
}

build_variant() {
  local variant="$1" backend="$2" payload_dir="$3" linux_payload="$4"
  local tree="$TMP/package-${variant}/$ROOT_NAME"
  local output="weiwei201906.lume-${VERSION}-${variant}.tar.gz"
  mkdir -p "$TMP/package-${variant}"
  cp -a "$PACKAGE_ROOT" "$tree"
  rm -rf "$tree/thirdparty/_install" "$tree/thirdparty/_install-windows"
  cp -a "$payload_dir" "$tree/thirdparty/_install"
  if [[ "$linux_payload" == "yes" ]]; then
    augment_linux_payload "$tree/thirdparty/_install"
  fi
  validate_package_tree "$variant" "$tree" "$backend" "no" "$linux_payload"
  make_archive "$tree" "$STAGE_OUT/$output"
  echo "wrote ${output}"
}

echo "== release matrix: archives =="
build_default
build_variant "linux-x64-gl" "opengl" "$LINUX_GL" "yes"
build_variant "windows-x64-gl" "opengl" "$WINDOWS_GL" "no"
build_variant "windows-x64-vulkan" "vulkan" "$WINDOWS_VULKAN" "no"
build_variant "windows-x64-d3d12" "d3d12" "$WINDOWS_D3D12" "no"

for name in "$DEFAULT_ARCHIVE" "${VARIANT_ARCHIVES[@]}"; do
  if [[ ! -s "$STAGE_OUT/$name" ]]; then
    echo "staged archive is missing: ${name}" >&2
    exit 1
  fi
done

echo "== release matrix: Form A descriptor (default archive) =="
"$PYTHON" scripts/emit-xpkg.py \
  --manifest mcpp.toml \
  --tarball "${STAGE_REL}/${DEFAULT_ARCHIVE}" \
  --asset "${DEFAULT_ARCHIVE}" \
  --output "${STAGE_REL}/weiwei201906.lume.lua"
DEFAULT_SHA="$(sha256_file "$STAGE_OUT/$DEFAULT_ARCHIVE")"
DESCRIPTOR_SHA="$(grep -oE 'sha256 = "[0-9a-f]{64}"' "$STAGE_OUT/weiwei201906.lume.lua" |
  sed -E 's/.*"([0-9a-f]{64})"/\1/' || true)"
if [[ "$DESCRIPTOR_SHA" != "$DEFAULT_SHA" ]]; then
  echo "descriptor sha256 '${DESCRIPTOR_SHA}' does not match default archive sha256 '${DEFAULT_SHA}'" >&2
  exit 1
fi

echo "== release matrix: manifest =="
"$PYTHON" - "$STAGE_REL" "$VERSION" "$COMMIT" <<'PY'
import hashlib
import json
import pathlib
import sys

stage = pathlib.Path(sys.argv[1])
version = sys.argv[2]
commit = sys.argv[3]
default_archive = f"weiwei201906.lume-{version}.tar.gz"


def sha256(name: str) -> str:
    path = stage / name
    if not path.is_file():
        raise SystemExit(f"missing release artifact: {name}")
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


variants = [
    {
        "variant": "linux-x64-gl",
        "platform": "linux",
        "arch": "x64",
        "backend": "opengl",
        "archive": f"weiwei201906.lume-{version}-linux-x64-gl.tar.gz",
        "payload_layout": "_install",
        "payload_marker": "opengl",
    },
    {
        "variant": "windows-x64-gl",
        "platform": "windows",
        "arch": "x64",
        "backend": "opengl",
        "archive": f"weiwei201906.lume-{version}-windows-x64-gl.tar.gz",
        "payload_layout": "_install",
        "payload_marker": "opengl",
    },
    {
        "variant": "windows-x64-vulkan",
        "platform": "windows",
        "arch": "x64",
        "backend": "vulkan",
        "archive": f"weiwei201906.lume-{version}-windows-x64-vulkan.tar.gz",
        "payload_layout": "_install",
        "payload_marker": "vulkan",
    },
    {
        "variant": "windows-x64-d3d12",
        "platform": "windows",
        "arch": "x64",
        "backend": "d3d12",
        "archive": f"weiwei201906.lume-{version}-windows-x64-d3d12.tar.gz",
        "payload_layout": "_install",
        "payload_marker": "d3d12",
    },
]
for entry in variants:
    entry["sha256"] = sha256(entry["archive"])

manifest = {
    "schema": 1,
    "package": "weiwei201906.lume",
    "version": version,
    "commit": commit,
    "default_archive": default_archive,
    "default_archive_sha256": sha256(default_archive),
    "descriptor": "weiwei201906.lume.lua",
    "descriptor_sha256": sha256("weiwei201906.lume.lua"),
    "default_payloads": [
        {"platform": "linux", "backend": "opengl", "layout": "_install", "marker": "opengl"},
        {
            "platform": "windows",
            "backend": "opengl",
            "layout": "_install-windows",
            "marker": "opengl",
        },
    ],
    "variants": variants,
    "exclusions": [
        {
            "platform": "linux",
            "backend": "vulkan",
            "reason": (
                "The pinned Tgfx revision has no X11 VulkanWindow surface; "
                "Linux stays on EGL/OpenGL."
            ),
        },
        {
            "platform": "macos",
            "backend": "opengl",
            "reason": (
                "CI-tested on arm64 (OpenGL/CGL) but not a released payload; "
                "no macOS payload is packaged."
            ),
        },
        {
            "platform": "macos",
            "backend": "metal",
            "reason": "Experimental opt-in; not built in CI and no macOS payload is packaged.",
        },
    ],
}
(stage / "release-matrix.json").write_text(
    json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n"
)
print(f"wrote release-matrix.json for {version} at {commit}")
PY

echo "== release matrix: checksums =="
: > "$STAGE_OUT/SHA256SUMS"
for name in "$DEFAULT_ARCHIVE" "${VARIANT_ARCHIVES[@]}" "weiwei201906.lume.lua" "release-matrix.json"; do
  printf '%s  %s\n' "$(sha256_file "$STAGE_OUT/$name")" "$name" >> "$STAGE_OUT/SHA256SUMS"
done
verify_checksums "$STAGE_OUT" "$STAGE_REL"

for name in "${EXPECTED_OUTPUTS[@]}"; do
  if [[ ! -s "$STAGE_OUT/$name" ]]; then
    echo "staged release output is missing: ${name}" >&2
    exit 1
  fi
done
for name in "${EXPECTED_OUTPUTS[@]}"; do
  mv -f "$STAGE_OUT/$name" "$DIST_DIR/$name"
done
rm -f "$SOURCE"
SOURCE=""

echo "== release matrix: final artifacts =="
verify_checksums "$DIST_DIR" "target/dist"
printf '  %s\n' "${EXPECTED_OUTPUTS[@]}"
echo "release matrix: ok (${DEFAULT_ARCHIVE} + ${#VARIANT_ARCHIVES[@]} variants)"
