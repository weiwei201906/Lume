#!/usr/bin/env bash
# Exercise the published Lume package exactly as a downstream user would, in a
# fresh mcpp sandbox that has no registry, index, toolchain, or build cache of
# its own:
#
#   1. verify the local version metadata with scripts/check-version.sh;
#   2. initialize an isolated MCPP_HOME with `mcpp self init`, assert through
#      `mcpp self env --format json` that every path is inside it, and run
#      `mcpp self doctor` (package home consistent, self-contained home);
#   3. inspect the mcpplibs descriptor that the fresh home fetched from the
#      public mcpp-index. If the manifest version is not in it, print a clear
#      SKIP and exit 0: the public archive does not exist yet, so there is
#      nothing to consume. Otherwise the descriptor must name the expected
#      release asset URL and SHA-256 on Linux, Windows and macOS; the release
#      archive is downloaded from that URL and its SHA-256 must match;
#   4. install gcc@16.2.0 into the sandbox, make it the default, and run
#      `mcpp self doctor` again;
#   5. `mcpp new` a scratch project, `mcpp add weiwei201906.lume@<version>`
#      against the public index (no path or git dependency, no index override),
#      replace its main with a headless Lume program, then `mcpp build` and
#      `mcpp run`; the program's "lume-sandbox-ok" marker and exit status are
#      asserted.
#
# The skip is deliberate: CI cannot require a public index entry for a version
# whose release has not happened yet. The CI job therefore runs on pushes to
# main, on v* tags and on workflow_dispatch, after the mcpp-index pull request
# has been merged; pull requests run check-version.sh and check-package.sh and
# never this script. A run that skips is reported as SKIP in the log and in the
# job summary and is not claimed as a pass.
#
# Usage:
#   scripts/check-sandbox.sh
#
# Environment:
#   PYTHON                 Python 3.11+ executable (default: python3, else python)
#   MCPP_EXPECTED_VERSION  mcpp version to require (default 2026.10.24.1, the
#                          pin in ci.yml/cd.yml and the package's floor)
#   LUME_KEEP_SANDBOX=1    keep the temporary sandbox for inspection
#   LUME_SANDBOX_ARCHIVES  optional local archive directory passed to mcpp as
#                          MCPP_ARCHIVES for the toolchain download (a local
#                          network workaround; CI leaves it unset and lets mcpp
#                          fetch the toolchain)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

fail() {
  printf 'sandbox check: FAIL: %s\n' "$*" >&2
  if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    printf '### mcpp sandbox consistency: FAILED\n\n%s\n' "$*" >>"$GITHUB_STEP_SUMMARY"
  fi
  exit 1
}

say() {
  printf 'sandbox check: %s\n' "$*"
}

skip() {
  printf 'sandbox check: SKIP: %s\n' "$*"
  if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    {
      printf '### mcpp sandbox consistency: SKIPPED\n\n'
      printf '%s\n\n' "$*"
      printf 'The public package path was not exercised, so this run is not a pass.\n'
      printf 'Rerun the workflow after the mcpp-index entry for this version is published.\n'
    } >>"$GITHUB_STEP_SUMMARY"
  fi
  exit 0
}

PYTHON="${PYTHON:-python3}"
if ! "$PYTHON" -c 'import tomllib' >/dev/null 2>&1; then
  if command -v python >/dev/null 2>&1 && python -c 'import tomllib' >/dev/null 2>&1; then
    PYTHON=python
  else
    fail "needs Python 3.11+ with tomllib; set PYTHON"
  fi
fi
command -v mcpp >/dev/null 2>&1 || fail "mcpp is not on PATH"
command -v curl >/dev/null 2>&1 || fail "curl is required to download the public release archive"

VERSION="$("$PYTHON" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
[[ -n "$VERSION" ]] || fail "could not read the version from mcpp.toml"

MCPP_PIN="${MCPP_EXPECTED_VERSION:-2026.10.24.1}"
MCPP_VERSION_OUTPUT="$(mcpp --version 2>&1)"
case "$MCPP_VERSION_OUTPUT" in
  *"$MCPP_PIN"*) say "mcpp $MCPP_PIN is installed" ;;
  *) fail "expected mcpp $MCPP_PIN, got: ${MCPP_VERSION_OUTPUT}" ;;
esac

# This step always runs, even when the public package is not published yet: a
# metadata disagreement in the checkout is a failure, never a skip.
say "checking local version metadata for v${VERSION}"
./scripts/check-version.sh

# Work under the runner's temporary directory (or target/ outside CI), in a
# directory that did not exist before this run.
if command -v cygpath >/dev/null 2>&1; then
  WORK_BASE="$(cygpath -u "${RUNNER_TEMP:-${TMPDIR:-$ROOT/target}}")"
else
  WORK_BASE="${RUNNER_TEMP:-${TMPDIR:-$ROOT/target}}"
fi
mkdir -p "$WORK_BASE"
SANDBOX="$(mktemp -d "${WORK_BASE%/}/lume-sandbox.XXXXXX")"

cleanup() {
  local status=$?
  if [[ "${LUME_KEEP_SANDBOX:-0}" == "1" ]]; then
    printf 'sandbox check: kept sandbox at %s\n' "$SANDBOX" >&2
  else
    rm -rf "$SANDBOX" 2>/dev/null || true
  fi
  exit "$status"
}
trap cleanup EXIT

MCPP_HOME_POSIX="${SANDBOX}/mcpp-home"
if command -v cygpath >/dev/null 2>&1; then
  # mcpp.exe is a native Windows program: hand it a Windows-style path even
  # though this script uses POSIX paths for its own file operations.
  MCPP_HOME="$(cygpath -m "$MCPP_HOME_POSIX")"
else
  MCPP_HOME="$MCPP_HOME_POSIX"
fi
export MCPP_HOME

# Keep the run hermetic. No ambient switch may point mcpp at another home, an
# offline cache, an archive directory, or a denied effect. CI sets none of
# these; XLINGS_HOME is cleared because the local user may have one.
unset MCPP_OFFLINE MCPP_LOCKED MCPP_ARCHIVES MCPP_DENY_EFFECTS \
  MCPP_ALLOW_HOST_LIBS MCPP_ALLOW_HOST_TOOLS XLINGS_HOME \
  XLINGS_MIRROR XLINGS_INSTALL_MIRROR 2>/dev/null || true
if [[ -n "${LUME_SANDBOX_ARCHIVES:-}" ]]; then
  export MCPP_ARCHIVES="$LUME_SANDBOX_ARCHIVES"
  say "using local archive directory ${MCPP_ARCHIVES} for the toolchain download"
fi

# Stay outside the Lume checkout: doctor and the consumer must not see the
# repository's own project state, target directory or toolchain.
cd "$SANDBOX"

say "initializing fresh mcpp home at ${MCPP_HOME}"
if ! mcpp self init --force --home "$MCPP_HOME"; then
  fail "mcpp self init --force --home ${MCPP_HOME} failed"
fi
[[ -f "${MCPP_HOME_POSIX}/config.toml" ]] || fail "self init did not create config.toml in the sandbox home"
[[ -d "${MCPP_HOME_POSIX}/indices/mcpplibs" ]] || fail "self init did not fetch the public mcpplibs index into the sandbox home"

say "asserting the home is isolated and initialized"
if ! mcpp self env --format json >"${SANDBOX}/self-env.json" 2>"${SANDBOX}/self-env.log"; then
  cat "${SANDBOX}/self-env.log" >&2
  fail "mcpp self env --format json failed"
fi
if ! "$PYTHON" - "${SANDBOX}/self-env.json" "$MCPP_HOME" "$MCPP_PIN" <<'PY'
import json
import os
import sys

path, expected_home, expected_version = sys.argv[1:4]


def fail(message):
    print(f"sandbox check: FAIL: self env: {message}", file=sys.stderr)
    raise SystemExit(1)


try:
    document = json.load(open(path, encoding="utf-8"))
except Exception as error:  # noqa: BLE001
    fail(f"cannot parse {path}: {error}")
data = document.get("data") or {}
if document.get("kind") != "mcpp.env":
    fail(f"unexpected document kind {document.get('kind')!r}")


def norm(value):
    return os.path.normcase(os.path.normpath(os.path.abspath(value)))


home = norm(expected_home)
if data.get("initialized") is not True:
    fail("home is not initialized")
if data.get("homeSource") != "environment":
    fail(f"homeSource is {data.get('homeSource')!r}, expected 'environment'")
if data.get("homeLocator"):
    fail(f"a home locator redirects the run: {data.get('homeLocator')!r}")
for key in ("mcppHome", "originalHome"):
    if norm(data.get(key) or "") != home:
        fail(f"{key} is {data.get(key)!r}, expected {expected_home!r}")
for key in ("registry", "xlingsHome", "buildCache", "config"):
    value = data.get(key) or ""
    if not value or not norm(value).startswith(home + os.sep):
        fail(f"{key} is {value!r}, outside the sandbox home {expected_home!r}")
if data.get("mcppVersion") != expected_version:
    fail(f"mcppVersion is {data.get('mcppVersion')!r}, expected {expected_version!r}")
print("sandbox check: self env is isolated: initialized home, no locator redirect, registry/xlings/cache/config under the sandbox")
PY
then
  fail "mcpp self env does not describe an isolated, initialized sandbox home"
fi

# `mcpp self doctor` exits nonzero for warnings as well as errors (for example
# when MSVC is not detected on a Windows host), so the gate parses the report:
# any error fails, the package home must be consistent, the home must be
# self-contained (no upstream), and the toolchain section is checked after
# gcc@16.2.0 is installed.
run_doctor() {
  local phase="$1"
  local output status
  set +e
  output="$(mcpp self doctor 2>&1)"
  status=$?
  set -e
  DOCTOR_OUTPUT="$output"
  printf '%s\n' "$output"
  say "self doctor (${phase}) exited ${status}; warnings are tolerated, errors are not"
  if printf '%s\n' "$output" | grep -Eq 'Doctor result:.*[1-9][0-9]* errors?'; then
    fail "mcpp self doctor reported errors (${phase})"
  fi
  if printf '%s\n' "$output" | grep -Eq '^[[:space:]]*error:'; then
    fail "mcpp self doctor printed an error (${phase})"
  fi
  if ! printf '%s\n' "$output" | awk '/Checking package home/{getline; if ($0 ~ /ok consistent/) found=1} END{exit !found}'; then
    fail "mcpp self doctor did not report the package home as consistent (${phase})"
  fi
  if ! printf '%s\n' "$output" | grep -Fq 'ok self-contained: no upstream'; then
    fail "mcpp self doctor did not report a self-contained home (${phase})"
  fi
}

say "running mcpp self doctor on the fresh home"
run_doctor init

# The public index descriptor was fetched from scratch into this home by
# self init. It is the same snapshot `mcpp add` resolves against. `mcpp add`
# itself accepts an unknown version (it exits 0 and adds it unchecked), so the
# descriptor is the only honest place to decide whether the version is public.
INDEX_ROOT="${MCPP_HOME_POSIX}/indices/mcpplibs/pkgs"
INDEX_DESCRIPTOR="$(find "$INDEX_ROOT" -type f -name 'weiwei201906.lume.lua' -print -quit 2>/dev/null || true)"
if [[ -z "$INDEX_DESCRIPTOR" || ! -f "$INDEX_DESCRIPTOR" ]]; then
  skip "the public mcpp-index snapshot has no weiwei201906.lume descriptor; v${VERSION} is not published yet"
fi

say "checking the public descriptor and release asset for v${VERSION}"
DESCRIPTOR_ENV="${SANDBOX}/descriptor.env"
if ! "$PYTHON" - "$INDEX_DESCRIPTOR" "$ROOT/mcpp.toml" "$VERSION" "$DESCRIPTOR_ENV" <<'PY'
import re
import sys
import tomllib
from pathlib import Path

descriptor_path, manifest_path, version, output_path = sys.argv[1:5]


def fail(message):
    print(f"sandbox check: FAIL: descriptor: {message}", file=sys.stderr)
    raise SystemExit(1)


text = Path(descriptor_path).read_text(encoding="utf-8")
package = tomllib.loads(Path(manifest_path).read_text(encoding="utf-8"))["package"]
namespace = package["namespace"]
name = package["name"]
repo = package["repo"].rstrip("/")


def block_at(source, open_index):
    """Return the text inside the balanced braces starting at open_index."""
    depth = 0
    index = open_index
    quote = None
    while index < len(source):
        char = source[index]
        if quote:
            if char == "\\":
                index += 2
                continue
            if char == quote:
                quote = None
        elif char in ("'", '"'):
            quote = char
        elif char == "-" and source.startswith("--", index):
            newline = source.find("\n", index)
            if newline == -1:
                return None
            index = newline
            continue
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return source[open_index + 1:index]
        index += 1
    return None


def table_block(source, key):
    match = re.search(r"(?m)^[ \t]*" + re.escape(key) + r"[ \t]*=[ \t]*\{", source)
    if not match:
        return None
    opened = source.find("{", match.start())
    return block_at(source, opened)


def version_entry(block):
    if block is None:
        return None
    match = re.search(r"\[\s*['\"]" + re.escape(version) + r"['\"]\s*\]\s*=\s*\{", block)
    if not match:
        return None
    opened = block.find("{", match.start())
    body = block_at(block, opened)
    if body is None:
        fail(f"unterminated entry for version {version}")
    return body


def entry_field(body, field):
    match = re.search(r"\b" + re.escape(field) + r"\s*=\s*\"([^\"]*)\"", body)
    return match.group(1) if match else None


for key, expected in (("namespace", namespace), ("name", name)):
    match = re.search(r"(?m)^[ \t]*" + key + r"[ \t]*=\s*\"([^\"]*)\"", text)
    if not match or match.group(1) != expected:
        fail(f"descriptor {key} is {match.group(1) if match else None!r}, expected {expected!r} from mcpp.toml")
match = re.search(r"(?m)^[ \t]*repo[ \t]*=\s*\"([^\"]*)\"", text)
if not match or match.group(1).rstrip("/") != repo:
    fail(f"descriptor repo is {match.group(1) if match else None!r}, expected {repo!r} from mcpp.toml")

xpm = table_block(text, "xpm")
if xpm is None:
    fail("descriptor has no xpm table")
blocks = {os_name: table_block(xpm, os_name) for os_name in ("linux", "windows", "macosx")}
if not any(version_entry(block) for block in blocks.values() if block is not None):
    Path(output_path).write_text("PUBLISHED=0\n", encoding="utf-8")
    print(f"sandbox check: public descriptor does not list version {version}")
    raise SystemExit(0)


def resolve(os_name, seen=()):
    block = blocks.get(os_name)
    if block is None:
        return None
    body = version_entry(block)
    if body is not None:
        return body
    ref = re.search(r"\bref\s*=\s*\"([^\"]+)\"", block)
    if ref:
        target = ref.group(1)
        if target in seen or target not in blocks:
            fail(f"{os_name} references unknown or cyclic platform {target!r} for version {version}")
        return resolve(target, seen + (os_name,))
    return None


resolved = {}
for os_name in ("linux", "windows", "macosx"):
    body = resolve(os_name)
    if body is None:
        fail(f"descriptor has no entry for version {version} on {os_name}, directly or by ref")
    entry_url = entry_field(body, "url")
    digest = entry_field(body, "sha256")
    if not entry_url or not digest:
        fail(f"{os_name} entry for {version} is missing url or sha256")
    if not re.fullmatch(r"[0-9a-f]{64}", digest):
        fail(f"{os_name} sha256 for {version} is not a 64-character lowercase hex digest: {digest!r}")
    resolved[os_name] = (entry_url, digest)
if len(set(resolved.values())) != 1:
    fail(f"platform entries for {version} disagree: {resolved}")

url, digest = resolved["linux"]
asset = f"{namespace}.{name}-{version}.tar.gz"
expected_url = f"{repo}/releases/download/v{version}/{asset}"
if url != expected_url:
    fail(f"descriptor url is {url!r}, expected {expected_url!r}")
Path(output_path).write_text(
    f"PUBLISHED=1\nARCHIVE_URL='{url}'\nARCHIVE_SHA='{digest}'\nASSET='{asset}'\n",
    encoding="utf-8",
)
print(f"sandbox check: public descriptor lists {namespace}.{name}@{version} for linux/windows/macosx by ref")
print(f"sandbox check: descriptor asset {asset}")
print(f"sandbox check: descriptor sha256 {digest}")
PY
then
  fail "the public descriptor for weiwei201906.lume@${VERSION} is inconsistent"
fi
# shellcheck disable=SC1090
source "$DESCRIPTOR_ENV"
if [[ "${PUBLISHED:-0}" != "1" ]]; then
  skip "the public mcpp-index snapshot does not carry weiwei201906.lume@${VERSION}; the version is not published yet"
fi

ASSET_DIR="${SANDBOX}/release-asset"
mkdir -p "$ASSET_DIR"
ARCHIVE="${ASSET_DIR}/${ASSET}"
say "downloading ${ARCHIVE_URL}"
if ! curl -fL --retry 4 --retry-delay 5 --retry-all-errors --connect-timeout 20 --max-time 900 \
  -o "$ARCHIVE" "$ARCHIVE_URL"; then
  fail "could not download the public release asset ${ARCHIVE_URL}"
fi
[[ -s "$ARCHIVE" ]] || fail "downloaded release asset is empty: ${ARCHIVE}"

ACTUAL_SHA="$("$PYTHON" - "$ARCHIVE" <<'PY'
import hashlib
import sys

digest = hashlib.sha256()
with open(sys.argv[1], "rb") as stream:
    for block in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(block)
print(digest.hexdigest())
PY
)"
if [[ "$ACTUAL_SHA" != "$ARCHIVE_SHA" ]]; then
  fail "downloaded release asset sha256 ${ACTUAL_SHA} does not match descriptor sha256 ${ARCHIVE_SHA}"
fi
say "downloaded release asset matches the descriptor sha256 ${ACTUAL_SHA}"

say "installing gcc@16.2.0 into the sandbox"
if ! mcpp toolchain install gcc@16.2.0; then
  fail "mcpp toolchain install gcc@16.2.0 failed"
fi
if ! mcpp toolchain default gcc@16.2.0; then
  fail "mcpp toolchain default gcc@16.2.0 failed"
fi

if ! mcpp self env --format json >"${SANDBOX}/self-env-toolchain.json" 2>"${SANDBOX}/self-env-toolchain.log"; then
  cat "${SANDBOX}/self-env-toolchain.log" >&2
  fail "mcpp self env --format json failed after toolchain install"
fi
if ! "$PYTHON" - "${SANDBOX}/self-env-toolchain.json" <<'PY'
import json
import sys

data = json.load(open(sys.argv[1], encoding="utf-8")).get("data") or {}
if data.get("defaultToolchain") != "gcc@16.2.0":
    print(
        f"sandbox check: FAIL: sandbox default toolchain is {data.get('defaultToolchain')!r}, expected 'gcc@16.2.0'",
        file=sys.stderr,
    )
    raise SystemExit(1)
print("sandbox check: sandbox default toolchain is gcc@16.2.0")
PY
then
  fail "gcc@16.2.0 is not the sandbox's default toolchain"
fi

say "running mcpp self doctor with gcc@16.2.0 selected"
run_doctor toolchain
if ! printf '%s\n' "$DOCTOR_OUTPUT" | grep -Fq 'gcc 16.2.0'; then
  fail "mcpp self doctor did not report gcc 16.2.0 as the selected toolchain"
fi

say "creating scratch consumer with mcpp new"
if ! mcpp new lume-sandbox-consumer; then
  fail "mcpp new lume-sandbox-consumer failed"
fi
CONSUMER="${SANDBOX}/lume-sandbox-consumer"
[[ -f "${CONSUMER}/mcpp.toml" ]] || fail "mcpp new did not create ${CONSUMER}/mcpp.toml"
cd "$CONSUMER"

say "adding weiwei201906.lume@${VERSION} from the public index"
if ! mcpp add "weiwei201906.lume@${VERSION}"; then
  fail "mcpp add weiwei201906.lume@${VERSION} failed"
fi
if ! "$PYTHON" - "${CONSUMER}/mcpp.toml" "$VERSION" <<'PY'
import sys
import tomllib

document = tomllib.load(open(sys.argv[1], "rb"))
version = sys.argv[2]
dependencies = document.get("dependencies") or {}
entry = None
if "weiwei201906.lume" in dependencies:
    entry = dependencies["weiwei201906.lume"]
if isinstance(dependencies.get("weiwei201906"), dict):
    entry = dependencies["weiwei201906"].get("lume")
if entry != version:
    print(
        f"sandbox check: FAIL: consumer dependency is {entry!r}, expected the exact public version string {version!r}",
        file=sys.stderr,
    )
    raise SystemExit(1)
if "indices" in document:
    print(
        "sandbox check: FAIL: consumer manifest overrides [indices]; the consumer must use the public default index",
        file=sys.stderr,
    )
    raise SystemExit(1)
print(f"sandbox check: consumer manifest pins weiwei201906.lume = {version!r} with no path or git source")
PY
then
  fail "the consumer does not use the public exact-version dependency"
fi

# Headless consumer: Options/Build, a concrete module import, a registered
# Widget subclass, WidgetTree focus/click dispatch, and layout. The same
# shape as scripts/check-package.sh's consumer, but resolved from the public
# index instead of a path dependency; it prints a marker so `mcpp run` is
# proven to have executed it.
cat >"${CONSUMER}/src/main.cpp" <<'EOF'
import std;
import lume;
import lume.widget.defaults;

namespace {

class Badge : public lume::Widget {
 public:
  Badge() {
    SetWidth(40.0F);
    SetHeight(20.0F);
    SetBackground(lume::Color::FromRgba8(80, 120, 200));
  }
};

auto Pointer(lume::PointerAction action, float x, float y) -> lume::PointerEvent {
  lume::PointerEvent event;
  event.action = action;
  event.button = lume::PointerButton::kLeft;
  event.x = x;
  event.y = y;
  return event;
}

}  // namespace

auto main() -> int {
  int clicks = 0;
  const auto style = lume::Widget::Options()
                         .WithWidth(320.0F)
                         .WithHeight(200.0F)
                         .WithPadding(8.0F)
                         .WithBackground(lume::Color::FromRgba8(24, 26, 32));
  auto root = lume::Column::Build(
      style.WithChildren(lume::Children(
          lume::Text::Build(lume::Widget::Options().WithText("Lume").WithFontSize(24.0F)),
          lume::Button::Build(lume::Widget::Options()
                                  .WithLabel("Click")
                                  .WithOnClick([&clicks] { ++clicks; })),
          lume::TextField::Build(lume::Widget::Options().WithPlaceholder("name")))));

  lume::WidgetRegistry::Instance().Register<Badge>("badge");
  auto badge = lume::WidgetRegistry::Instance().Create("badge");
  if (badge == nullptr) {
    return 1;
  }
  root->AddChild(badge);
  root->Layout(320.0F, 200.0F);

  if (root->Children().size() != 4) {
    return 1;
  }
  auto label = std::dynamic_pointer_cast<lume::Text>(root->Children().at(0));
  auto button = std::dynamic_pointer_cast<lume::Button>(root->Children().at(1));
  auto field = std::dynamic_pointer_cast<lume::TextField>(root->Children().at(2));
  if (label == nullptr || button == nullptr || field == nullptr) {
    return 1;
  }

  lume::WidgetTree tree;
  tree.Mount(root);
  field->RequestFocus();
  const bool focused = tree.IsFocused(field.get());
  const auto button_bounds = button->Bounds();
  if (button_bounds.Width() <= 0.0F || button_bounds.Height() <= 0.0F) {
    return 1;
  }
  (void)tree.DispatchPointer(
      Pointer(lume::PointerAction::kDown, button_bounds.left + 2.0F, button_bounds.top + 2.0F));
  (void)tree.DispatchPointer(
      Pointer(lume::PointerAction::kUp, button_bounds.left + 2.0F, button_bounds.top + 2.0F));
  const bool clicked = clicks == 1;

  const lume::Rect& root_bounds = root->Bounds();
  const lume::Rect& label_bounds = label->Bounds();
  const lume::Rect& badge_bounds = badge->Bounds();
  const bool root_sized = root_bounds.Width() == 320.0F && root_bounds.Height() == 200.0F;
  const bool label_laid_out = label_bounds.Width() > 0.0F && label_bounds.Height() > 0.0F;
  const bool badge_laid_out = badge_bounds.Width() > 0.0F && badge_bounds.Height() == 20.0F;
  const bool inside = label_bounds.left >= root_bounds.left &&
                      label_bounds.top >= root_bounds.top &&
                      badge_bounds.right <= root_bounds.right + 0.001F &&
                      badge_bounds.bottom <= root_bounds.bottom + 0.001F;
  if (!(focused && clicked && root_sized && label_laid_out && badge_laid_out && inside)) {
    return 1;
  }
  std::println("lume-sandbox-ok");
  return 0;
}
EOF

say "building the public consumer with mcpp build"
if ! mcpp build; then
  fail "mcpp build failed for the public weiwei201906.lume@${VERSION} consumer"
fi

say "running the public consumer with mcpp run"
set +e
RUN_OUTPUT="$(mcpp run 2>&1)"
RUN_STATUS=$?
set -e
printf '%s\n' "$RUN_OUTPUT"
if [[ "$RUN_STATUS" -ne 0 ]]; then
  fail "mcpp run exited with status ${RUN_STATUS}"
fi
if ! printf '%s\n' "$RUN_OUTPUT" | grep -Fq 'lume-sandbox-ok'; then
  fail "mcpp run did not execute the consumer program (no lume-sandbox-ok marker)"
fi
say "public consumer built, linked and ran: lume-sandbox-ok"

if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
  {
    printf '### mcpp sandbox consistency: PASSED\n\n'
    printf 'Fresh MCPP_HOME, gcc@16.2.0, `mcpp new` + `mcpp add weiwei201906.lume@%s` from the public index, `mcpp build`, `mcpp run` (lume-sandbox-ok), `mcpp self doctor` home consistency, and descriptor/release SHA-256 %s all passed.\n' "$VERSION" "$ACTUAL_SHA"
  } >>"$GITHUB_STEP_SUMMARY"
fi

say "PASS: v${VERSION} is consistent and consumable from the public mcpp-index in a fresh sandbox (sha256 ${ACTUAL_SHA})"
