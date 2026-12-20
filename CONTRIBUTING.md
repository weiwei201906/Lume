# Contributing to Lume

Lume is a C++23 module library built with **`mcpp`** and **GCC**. Issues and pull
requests are welcome; keep changes small and reviewable. Documentation changes
follow [docs/style.md](docs/style.md).

## Setup

Requirements: **`mcpp` 2026.12.18.1** (CI pin; `mcpplibs.os` 0.4.14 needs >=
2026.12.13.1), **GCC 16.2**, **CMake 3.20+**, **Bash** (**Git Bash** on Windows),
**clang-format**, **clang-tidy**, and initialized submodules. Build the native
stack once per checkout:

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
```

On Windows, use the **MSYS2 MINGW64** shell and the mcpp MinGW GCC 16.2
toolchain. Set `CC` and `CXX` to the mcpp toolchain binaries if they are not on
`PATH`, and set `CMAKE_MAKE_PROGRAM` to `mingw32-make` if CMake cannot find it.
Windows CI runs the same headless tests as Linux. macOS arm64 OpenGL/CGL runs the
same headless build/tests in CI and is not a released payload; see
[docs/backends.md](docs/backends.md).

## Local gates

**`scripts/check.sh`** is the single entry point for the gates CI runs:

```bash
./scripts/check.sh --fast      # version metadata, ASCII, clang-format
./scripts/check.sh --tidy      # glog header, then clang-tidy
./scripts/check.sh --package   # source archive, SHA-256, headless consumer
./scripts/check.sh --sandbox   # post-merge public-package check
./scripts/check.sh --all       # fast, build, test, bench, tidy, package
```

For fast feedback, run `./scripts/check.sh --fast`, `./scripts/build.sh`, and
`./scripts/test.sh`. `--tidy` needs initialized submodules and native headers
from `scripts/build-thirdparty.sh`; it generates the glog header itself.
`--package` requires a clean Git tree because it publishes the committed `HEAD`;
commit or stash first. `--sandbox` needs the current version in the public
mcpp-index and its release asset on GitHub, and is not part of pull-request CI.

### Tidy

Tidy is the slowest gate. `LUME_TIDY_JOBS` sets the worker count (`1` =
serial); `LUME_TIDY_SHARD=0/2` and `1/2` split translation units across CI jobs
(the union covers every TU), and `LUME_TIDY_ONLY` is a local subset filter that
cannot combine with diff selection. Report the job count and wall time when
proposing a tidy change.

Pull-request CI sets `LUME_TIDY_DIFF_BASE` to the PR base SHA, so only affected
translation units run (`src/**` -> library unity TU, `tests/<name>.cpp` ->
`tests_<name>`, linted `platform/*.cpp` -> its TU). Shared or unmapped headers
under `tests/` or `platform/`, tidy tooling (`.clang-tidy`, `scripts/tidy.sh`,
`scripts/check.sh`, `.github/workflows/**`), and thirdparty or its tooling
changes fall back to the full set; a diff with no linted TU skips cleanly. Full
coverage runs on main and `v*` pushes, manual dispatch, CD preflight, and the
**nightly schedule (daily at 03:17 UTC)**. Preview locally with
`LUME_TIDY_DIFF_BASE=origin/main ./scripts/tidy.sh`; add `LUME_TIDY_DRY_RUN=1`
to print the selection without invoking clang-tidy.

## Pull requests

| Change | Minimum local gate |
| --- | --- |
| Docs, README, GitDiagram refresh | `--fast` |
| Tests only | `--fast`, then `mcpp test <pattern>` |
| `src/`, `platform/`, `build.mcpp`, scripts | `--fast`, build, full tests, bench, tidy |
| Release metadata / version bump | `--fast`, `--all`, then tag |
| Package or workflow change | `--all` plus a manual workflow dispatch where possible |

PR CI runs lint (`--fast`), differential clang-tidy, the Linux+Windows
build/test/bench matrix, and the Linux package consumer check; docs-only changes
(`**.md`, `docs/**`, `LICENSE`, issue templates) skip CI, and newer runs for the
same ref cancel the previous run. The Windows job does not run lint, tidy, or
package steps. Tidy failures print per-translation-unit logs under `.tidy/logs/`.

Rules:

- Keep each diff focused; do not mix a release bump with unrelated refactors.
- Add a regression test for behavior changes; use `tests/test_support.h`
  (`LUME_TEST`, `LUME_CHECK`, `LUME_CHECK_EQ`) for new tests.
- Keep source, scripts, workflows, and docs **ASCII-only** with LF line endings
  and no trailing whitespace, and follow **Google C++ style**; run
  **`./scripts/check.sh --fast`** before pushing.
- Do not add a `NOLINT` without a comment explaining why the diagnostic is
  wrong or the spelling is required by the standard or library.
- Update `docs/` when behavior or contracts change. [docs/architecture.md](docs/architecture.md)
  is the normative design; the README GitDiagram is a generated overview. Follow
  [docs/style.md](docs/style.md) for documentation changes, and update release
  notes or `CHANGELOG.md` plus version metadata for user-facing releases.
- Write an imperative, ASCII commit subject such as `docs: tighten README and
  CONTRIBUTING`; keep commits scoped to the PR's change, and describe what
  changed and why in the PR.
