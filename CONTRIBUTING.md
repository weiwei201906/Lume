# Contributing to Lume

Lume is a C++23 module library built with `mcpp` 2026.12.18.1 and GCC 16.2.
Issues and pull requests are welcome; keep changes small and reviewable.

## Setup

Requirements:

- `mcpp` 2026.12.18.1 (the version CI pins; `mcpplibs.os` needs >= 2026.12.13.1)
- GCC 16.2 via mcpp's toolchain, CMake 3.20+, and Bash (Git Bash on Windows)
- clang-format and clang-tidy for the quality gates
- Git submodules initialized (`./scripts/bootstrap.sh`)

Build the native stack once per checkout:

```bash
./scripts/bootstrap.sh
./scripts/build-thirdparty.sh
```

On Windows, use the MSYS2 MINGW64 shell and the mcpp MinGW GCC 16.2 toolchain.
The Windows CI job sets `CC`/`CXX` to the mcpp toolchain when building the
thirdparty stack and runs the same headless tests as Linux. macOS remains
experimental and is not a required CI job; see [docs/backends.md](docs/backends.md).

## Local gates

`scripts/check.sh` is the single entry point for the gates CI runs:

```bash
./scripts/check.sh --fast      # version metadata, ASCII, clang-format
./scripts/check.sh --tidy      # glog header, then clang-tidy
./scripts/check.sh --package   # source archive, SHA, clean consumer (clean tree)
./scripts/check.sh --all       # fast, build, test, bench, tidy, package
```

Fast feedback while editing:

```bash
./scripts/check.sh --fast
./scripts/build.sh
./scripts/test.sh
```

`scripts/build-thirdparty.sh` must have been run, and the submodules must be
present, before `--tidy` works. `--tidy` generates the glog header
itself so a fresh checkout does not need to copy the commands from CI.
`--package` requires a clean Git tree because it publishes the committed HEAD;
commit or stash before running it.

Tidy is the slowest gate. `LUME_TIDY_JOBS` controls the worker count
(`1` reproduces serial execution); the default uses available parallelism with
a conservative cap. Use `LUME_TIDY_JOBS=4` on a laptop if the default is too
aggressive. `LUME_TIDY_SHARD=0/2` and `1/2` split the translation units across
two CI jobs (`LUME_TIDY_ONLY` is a local subset filter); the union of all
shards covers every TU. Report the job count and wall time when a tidy change
is proposed.

Pull-request CI lints only the translation units affected by the diff. The
tidy job sets `LUME_TIDY_DIFF_BASE` to the pull request's base SHA, and
`scripts/tidy.sh` maps changed paths to TUs: `src/**` runs the library unity TU,
`tests/<name>.cpp` runs `tests_<name>`, and a linted `platform/*.cpp` adapter
runs its own TU. Shared or unmapped sources under `tests/` or `platform/`
(`tests/*.h`, `platform/*.h`), tidy tooling (`.clang-tidy`, `scripts/tidy.sh`,
`scripts/check.sh`, `.github/workflows/**`), and thirdparty or its tooling
changes fall back to the full set; a diff with no linted TU prints a skip and
exits 0. Full coverage stays on pushes to main and `v*` tags, manual dispatch,
CD preflight, and the nightly schedule (daily at 03:17 UTC), which is where
cross-TU effects of a `src` change (for example on test TUs) are caught. Run
the differential selection locally with
`LUME_TIDY_DIFF_BASE=origin/main ./scripts/tidy.sh`; add `LUME_TIDY_DRY_RUN=1`
to print the selected TUs without invoking clang-tidy. `LUME_TIDY_ONLY` and
`LUME_TIDY_DIFF_BASE` cannot be combined.

`scripts/check.sh --sandbox` is a post-merge public-package check: it needs the
current version in the public mcpp-index and its release asset on GitHub. It is
not part of pull-request CI.

## Which gate for which change

| Change | Minimum local gate |
| --- | --- |
| Docs, README, GitDiagram refresh | `--fast` |
| Tests only | `--fast`, then `mcpp test <pattern>` |
| `src/`, `platform/`, `build.mcpp`, scripts | `--fast`, build, full tests, bench, tidy |
| Release metadata / version bump | `--fast`, `--all`, then tag |
| Package or workflow change | `--all` plus a manual workflow dispatch where possible |

CI runs lint (`--fast`), differential tidy on pull requests (full tidy on
pushes, the nightly schedule, and manual dispatch), a Linux+Windows
build/test/bench matrix, and the package consumer check; CD reuses the build
gates, runs full tidy in its preflight, and requires release notes. Tidy
failures print per-translation-unit logs under `.tidy/logs/`.

## Pull requests

- Keep the diff focused; do not mix a release bump with unrelated refactors.
- Add a regression test for behavior changes; use `tests/test_support.h`
  (`LUME_TEST`, `LUME_CHECK`, `LUME_CHECK_EQ`) for new tests.
- Keep source, scripts, workflows, and docs ASCII-only and Google-style; run
  `--fast` before pushing.
- Do not add a NOLINT without a comment explaining why the diagnostic is
  wrong or the spelling is required by the standard/library.
- Update `docs/` when behavior or contracts change. `docs/architecture.md` is
  the normative design; the README GitDiagram is a generated overview.



