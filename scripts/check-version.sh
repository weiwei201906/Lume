#!/usr/bin/env bash
# Verify the release version is recorded consistently in every place that
# carries it:
#
#   1. mcpp.toml [package].version
#   2. src/config/config.cppm kLumeVersion (the runtime banner and --version)
#   3. docs/release-notes/v<version>.md (the file the release uses as notes)
#   4. the current-version section of CHANGELOG.md (a leading Unreleased
#      section is allowed, as Keep a Changelog recommends)
#   5. the README "current release is" link
#
# Usage:
#   scripts/check-version.sh [expected-version]
#
# The optional expected version may be a tag or a bare version ("v0.1.5" or
# "0.1.5"). CD passes the resolved tag so a mismatched tag fails before any
# artifact is built or published. Without an argument the manifest version is
# the reference.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

ok() {
  printf 'version check: %s: ok\n' "$1"
}

fail() {
  printf 'version check: %s: %s\n' "$1" "$2" >&2
  exit 1
}

MANIFEST_VERSION="$(sed -n 's/^version[[:space:]]*=[[:space:]]*"\([^"]*\)".*/\1/p' mcpp.toml | head -n 1)"
if [[ -z "$MANIFEST_VERSION" ]]; then
  fail "mcpp.toml" "could not read [package].version"
fi
ok "mcpp.toml version ${MANIFEST_VERSION}"

if [[ $# -gt 0 && -n "$1" ]]; then
  EXPECTED="${1#v}"
  if [[ "$EXPECTED" != "$MANIFEST_VERSION" ]]; then
    fail "tag" "expected ${EXPECTED} but mcpp.toml has ${MANIFEST_VERSION}"
  fi
  ok "tag ${EXPECTED} matches mcpp.toml"
fi
VERSION="$MANIFEST_VERSION"

HEADER_VERSION="$(sed -n 's/.*kLumeVersion[[:space:]]*=[[:space:]]*"\([^"]*\)".*/\1/p' src/config/config.cppm | head -n 1)"
if [[ "$HEADER_VERSION" != "$VERSION" ]]; then
  fail "src/config/config.cppm" "kLumeVersion is '${HEADER_VERSION:-<missing>}', expected '${VERSION}'"
fi
ok "src/config/config.cppm kLumeVersion ${HEADER_VERSION}"

NOTES="docs/release-notes/v${VERSION}.md"
if [[ ! -f "$NOTES" ]]; then
  fail "release notes" "missing ${NOTES}"
fi
if [[ ! -s "$NOTES" ]]; then
  fail "release notes" "${NOTES} is empty"
fi
NOTES_HEADING="$(head -n 1 "$NOTES")"
if [[ "$NOTES_HEADING" != "# Lume v${VERSION}" ]]; then
  fail "release notes" "${NOTES} starts with '${NOTES_HEADING}', expected '# Lume v${VERSION}'"
fi
ok "release notes ${NOTES}"

CHANGELOG_VERSION="$(sed -n 's/^## \[\([^]]*\)\].*/\1/p' CHANGELOG.md | grep -v '^Unreleased$' | head -n 1)"
if [[ "$CHANGELOG_VERSION" != "$VERSION" ]]; then
  fail "CHANGELOG.md" "top section is '${CHANGELOG_VERSION:-<missing>}', expected '${VERSION}'"
fi
ok "CHANGELOG.md top section ${CHANGELOG_VERSION}"

ESCAPED_VERSION="${VERSION//./\\.}"
if ! tr '\n' ' ' <README.md |
  grep -Eq "current release is[[:space:]]*\[v${ESCAPED_VERSION}\]\(docs/release-notes/v${ESCAPED_VERSION}\.md\)"; then
  fail "README.md" "the current release link does not point at docs/release-notes/v${VERSION}.md"
fi
ok "README.md current release link v${VERSION}"

printf 'version check: ok (%s)\n' "$VERSION"
