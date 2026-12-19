## Summary

<!-- What changed, and which layer (widget/layout/render/engine/embedder/build)? -->

## Why

<!-- The problem this solves. Link the issue with "Fixes #..." when applicable. -->

## Verification

<!-- Exact commands and results, not just "tests pass". -->

- [ ] `./scripts/check.sh --fast` (version, ASCII, formatting)
- [ ] `mcpp build`
- [ ] `mcpp test`
- [ ] `./scripts/bench.sh` (release budgets; required for hot-path changes)
- [ ] `./scripts/check.sh --tidy` (clang-tidy; see `CONTRIBUTING.md` for prerequisites)
- [ ] `./scripts/check.sh --package` (required when touching packaging, `build.mcpp`, or the public API; clean tree)
- [ ] `./scripts/check-version.sh` (required when touching version metadata)
- [ ] `./scripts/check.sh --sandbox` (post-merge public-package check, when applicable)
- [ ] Backend smoke run, when the change touches the embedder or renderer

## Checklist

- [ ] Public module exports and documented layering are preserved.
- [ ] No second renderer, layout engine, or logging library was added.
- [ ] New behavior has a test, or the PR explains why it is not unit-testable.
- [ ] Release metadata stays in sync: `mcpp.toml`, `kLumeVersion`, release notes, `CHANGELOG.md`, and the README current-release link; `./scripts/check-version.sh` passes.
- [ ] Commit history is small and scoped to this change.
