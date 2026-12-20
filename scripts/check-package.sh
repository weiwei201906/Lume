#!/usr/bin/env bash
# Reproduce the parts of mcpp-index CI that can run inside the Lume repository:
# Form A descriptor generation, xpkg parsing, platform parity, independent
# SHA-256 verification, and a headless downstream consumer build.
#
# Fail-closed contract:
#   - target/dist tarballs for the manifest version are removed before build,
#     so a failed run can never be satisfied by a stale archive;
#   - scripts/make-source-archive.sh must create exactly one fresh source tarball
#     from committed HEAD (mcpp publish --dry-run is not used because its
#     2026.12.18.1 hashing step fails on CI/host; descriptor generation and
#     xpkg parsing still use mcpp);
#   - the tarball digest is computed independently with sha256sum (not by
#     reusing emit-xpkg.py's hash), recorded in target/dist/SHA256SUMS and
#     checked against that file, and compared with the digest embedded in the
#     generated Form A descriptor;
#   - the consumer builds and runs headless (widget tree only, no window),
#     covering Options/Build, a concrete module import, a registered Widget
#     subclass, WidgetTree focus/click dispatch, and layout.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PYTHON="${PYTHON:-python3}"
if ! "$PYTHON" -c 'import tomllib' >/dev/null 2>&1; then
  if command -v python >/dev/null 2>&1 && python -c 'import tomllib' >/dev/null 2>&1; then
    PYTHON=python
  else
    echo "package check needs Python 3.11+ with tomllib; set PYTHON" >&2
    exit 1
  fi
fi
cd "$ROOT"

if [[ -n "$(git status --porcelain)" ]]; then
  echo "package check needs a clean working tree" >&2
  git status --short >&2
  exit 1
fi

VERSION="$("$PYTHON" -c 'import tomllib; print(tomllib.load(open("mcpp.toml", "rb"))["package"]["version"])')"
DIST_DIR="$ROOT/target/dist"
INSTALL_DIR="${LUME_INSTALL_DIR:-$ROOT/thirdparty/_install}"
THIRDPARTY_DIR="${LUME_THIRDPARTY_DIR:-$ROOT/thirdparty}"

if [[ ! -f "$INSTALL_DIR/lib/tgfx.a" ]]; then
  TGFX_LIB="$(find "$INSTALL_DIR" -name 'tgfx.a' -print -quit 2>/dev/null || true)"
  if [[ -z "$TGFX_LIB" ]]; then
    echo "native install tree is missing tgfx.a under: $INSTALL_DIR" >&2
    exit 1
  fi
fi

TMP="${TMPDIR:-$ROOT/target}/lume-package-check"
rm -rf "$TMP"
mkdir -p "$TMP"
trap 'rm -rf "$TMP"' EXIT

# Prints the SHA-256 of one file. sha256sum is the primary, independent
# implementation; the Python fallback keeps the script usable on hosts without
# coreutils. It never calls emit-xpkg.py, so a broken generator is caught.
sha256_file() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | awk '{print $1}'
  else
    "$PYTHON" -c 'import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "$1"
  fi
}

echo "== package: clean stale artifacts for ${VERSION} =="
mkdir -p "$DIST_DIR"
shopt -s nullglob
STALE=("$DIST_DIR"/*"lume-${VERSION}.tar.gz" "$DIST_DIR/SHA256SUMS")
shopt -u nullglob
if (( ${#STALE[@]} > 0 )); then
  printf 'package: removing stale %s\n' "${STALE[@]#"$ROOT"/}"
  rm -f "${STALE[@]}"
fi

echo "== package: source archive =="
if ! ./scripts/make-source-archive.sh; then
  echo "package: source archive creation failed" >&2
  exit 1
fi

shopt -s nullglob
TARBALLS=("$DIST_DIR"/*"lume-${VERSION}.tar.gz")
shopt -u nullglob
if (( ${#TARBALLS[@]} != 1 )); then
  echo "package: expected exactly one fresh *lume-${VERSION}.tar.gz under target/dist, found ${#TARBALLS[@]}" >&2
  printf '  %s\n' "${TARBALLS[@]}" >&2
  exit 1
fi
TARBALL="${TARBALLS[0]}"
if [[ ! -s "$TARBALL" ]]; then
  echo "package: publish produced an empty tarball: $TARBALL" >&2
  exit 1
fi
ASSET="$(basename "$TARBALL")"

echo "== package: Form A descriptor =="
DESCRIPTOR="$TMP/weiwei201906.lume.lua"
"$PYTHON" "$ROOT/scripts/emit-xpkg.py" \
  --manifest "$ROOT/mcpp.toml" \
  --tarball "$TARBALL" \
  --asset "$ASSET" \
  --output "$DESCRIPTOR"
mcpp xpkg parse --all-os "$DESCRIPTOR"

if ! grep -Fq "releases/download/v${VERSION}/${ASSET}" "$DESCRIPTOR" ||
   ! grep -Fq "['${VERSION}']" "$DESCRIPTOR"; then
  echo "package: descriptor does not reference v${VERSION}/${ASSET}" >&2
  exit 1
fi

echo "== package: independent SHA-256 verification =="
ACTUAL_SHA="$(sha256_file "$TARBALL")"
if [[ ! "$ACTUAL_SHA" =~ ^[0-9a-f]{64}$ ]]; then
  echo "package: could not compute a SHA-256 for $TARBALL" >&2
  exit 1
fi
REL_TARBALL="target/dist/${ASSET}"
printf '%s  %s\n' "$ACTUAL_SHA" "$REL_TARBALL" >"$DIST_DIR/SHA256SUMS"
if command -v sha256sum >/dev/null 2>&1; then
  (cd "$ROOT" && sha256sum -c "target/dist/SHA256SUMS")
else
  if [[ "$(sha256_file "$TARBALL")" != "$ACTUAL_SHA" ]]; then
    echo "package: SHA256SUMS verification failed for $REL_TARBALL" >&2
    exit 1
  fi
  echo "${REL_TARBALL}: OK (sha256)"
fi

DESCRIPTOR_SHA="$(grep -oE 'sha256 = "[0-9a-f]{64}"' "$DESCRIPTOR" | sed -E 's/.*"([0-9a-f]{64})"/\1/' || true)"
if [[ -z "$DESCRIPTOR_SHA" ]] || [[ "$DESCRIPTOR_SHA" == *$'\n'* ]]; then
  echo "package: descriptor must contain exactly one sha256 digest" >&2
  exit 1
fi
if [[ "$DESCRIPTOR_SHA" != "$ACTUAL_SHA" ]]; then
  echo "package: descriptor sha256 (${DESCRIPTOR_SHA}) does not match tarball sha256 (${ACTUAL_SHA})" >&2
  exit 1
fi
echo "package: tarball sha256 ${ACTUAL_SHA} matches descriptor and SHA256SUMS"

echo "== package: downstream consumer (headless) =="
CONSUMER="$TMP/consumer"
DEP_PATH="$ROOT"
if command -v cygpath >/dev/null 2>&1; then
  DEP_PATH="$(cygpath -m "$ROOT")"
fi
mkdir -p "$CONSUMER/src"
cat >"$CONSUMER/mcpp.toml" <<EOF
[package]
name = "lume-package-consumer"
version = "0.0.0"
standard = "c++23"

[dependencies]
weiwei201906.lume = { path = "$DEP_PATH" }
EOF
# The consumer exercises the fluent Options/Build factories, a concrete module
# import, a user-defined Widget subclass registered through the factory
# registry, WidgetTree focus/click dispatch, and headless layout. Failing any of
# these regresses the package's public composition surface.
cat >"$CONSUMER/src/main.cpp" <<'EOF'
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
  return (focused && clicked && root_sized && label_laid_out && badge_laid_out && inside) ? 0 : 1;
}
EOF

LUME_THIRDPARTY_DIR="$THIRDPARTY_DIR" \
LUME_INSTALL_DIR="$INSTALL_DIR" \
  bash -c 'cd "$1" && mcpp build && mcpp run' _ "$CONSUMER"

echo "package check: ok"
