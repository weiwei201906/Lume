# Documentation style

Lume docs are **short, current, and normative where they describe contracts**.
The source and tests win when prose and code disagree; update this page when a
new rule is needed.

## Voice and structure

- Write **one idea per paragraph**, in the present tense. Prefer a bullet or
  table to a long paragraph.
- State **what is true and what to do**; drop history, filler, and repeated
  caveats. Historical detail belongs in release notes or CHANGELOG.
- Start each page with a **one-sentence purpose**, then the reader's next step.
- Use `##` for sections and `###` for subsections. Do not skip heading levels.
- Use **bold** for key terms, rules, limits, defaults, and decisions: **one to
  three phrases per paragraph**, not whole sentences or paragraphs.
- Put API names, flags, file paths, commands, and values in `code`.
- Prefer **Markdown tables** for matrices, defaults, and comparisons. Do not use
  ASCII-art boxes or repeated punctuation separators.
- Write schedules as prose (for example, **daily at 03:17 UTC**); reserve cron
  syntax for workflow files.
- Keep files **ASCII-only**, with LF line endings and no trailing whitespace.
- Every fenced block must name its language (`bash`, `cpp`, `toml`, `text`).
  Keep examples minimal and runnable or clearly marked as sketches.

## Links and facts

- Use **relative links** within the repository; link the exact page instead of
  repeating its content. Link external services only where they are part of the
  workflow.
- Keep one normative home for each contract: **architecture** for layers,
  frames, lifetimes, and limits; **widgets** for API and behavior; **packaging**
  for artifacts; **backends** for platform support; **coroutines** for that
  model.
- Check **version, default, and API names** against `mcpp.toml` and the source
  before saving. Release notes and CHANGELOG are history and should not be
  rewritten to match current behavior.

## Generated content

- **Do not hand-edit** the Mermaid block between `<!-- GITDIAGRAM:MERMA:START -->`
  and `<!-- GITDIAGRAM:MERMA:END -->`; `scripts/refresh-gitdiagram.py` owns it.
  The GitDiagram summary picture above it is a hotlink and refreshes in place.
- Keep the generated flowchart **visible**, next to the dynamic overview. The
  workflow `.github/workflows/gitdiagram.yml` refreshes the block on a schedule
  and on manual dispatch.

## Review checklist

- [ ] Purpose and next step are visible at the top.
- [ ] Key rules, defaults, and limits are **bold**.
- [ ] No contradiction with source, tests, or another docs page.
- [ ] Relative links resolve; no stale version or job names.
- [ ] ASCII, LF, fenced language tags, and no stray `* * *` or `+---+` art.
