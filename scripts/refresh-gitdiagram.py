#!/usr/bin/env python3
"""Refresh the generated Mermaid flowcharts (README and architecture docs) from GitDiagram's Markdown twin.

GitDiagram publishes a Markdown rendering of the current architecture at
https://gitdiagram.com/<owner>/<repo>.md. This script extracts its first
```mermaid block and replaces each target's content between two HTML comment
markers. The dynamic summary picture above the flowchart is a separate hotlink;
both are refreshed from GitDiagram when its diagram is regenerated.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
import urllib.error
import urllib.request

DEFAULT_URL = "https://gitdiagram.com/weiwei201906/lume.md"
DEFAULT_TARGETS = ("README.md", "docs/architecture.md", "docs/zh/architecture.md")
START = "<!-- GITDIAGRAM:MERMA:START -->"
END = "<!-- GITDIAGRAM:MERMA:END -->"


def fetch_mermaid(url: str) -> str:
    request = urllib.request.Request(
        url,
        headers={
            "User-Agent": "lume-gitdiagram-refresh/1.0 (+https://github.com/weiwei201906/Lume)",
            "Accept": "text/markdown, text/plain; charset=utf-8",
        },
    )
    with urllib.request.urlopen(request, timeout=30) as response:
        markdown = response.read().decode("utf-8")
    match = re.search(r"```mermaid\r?\n(.*?)\r?\n```", markdown, re.DOTALL)
    if match is None:
        raise SystemExit("GitDiagram markdown has no ```mermaid block")
    block = match.group(1).strip("\n")
    if not block:
        raise SystemExit("GitDiagram mermaid block is empty")
    non_ascii = sorted({character for character in block if ord(character) > 0x7F})
    if non_ascii:
        raise SystemExit(f"GitDiagram mermaid block is not ASCII: {non_ascii!r}")
    if "<!--" in block or "```" in block:
        raise SystemExit("GitDiagram mermaid block contains reserved Markdown markers")
    return block


def render(readme: str, block: str) -> str:
    if readme.count(START) != 1 or readme.count(END) != 1 or readme.index(START) > readme.index(END):
        raise SystemExit("README must contain exactly one ordered GITDIAGRAM:MERMA marker pair")
    start = readme.index(START) + len(START)
    end = readme.index(END)
    replacement = "\n```mermaid\n" + block + "\n```\n"
    return readme[:start] + replacement + readme[end:]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default=DEFAULT_URL, help="GitDiagram Markdown twin URL")
    parser.add_argument(
        "--target",
        action="append",
        default=None,
        help="Markdown file with GITDIAGRAM markers (repeatable; default: README + architecture docs)",
    )
    parser.add_argument("--check", action="store_true", help="exit 1 if any target is stale; do not write")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    targets = [root / name for name in (args.target or DEFAULT_TARGETS)]
    block = fetch_mermaid(args.url)
    stale: list[pathlib.Path] = []
    for readme_path in targets:
        if not readme_path.exists():
            if readme_path.name == "README.md":
                raise SystemExit(f"missing target {readme_path}")
            continue
        before = readme_path.read_text(encoding="utf-8")
        after = render(before, block)
        if after == before:
            print(f"{readme_path.relative_to(root)}: up to date")
            continue
        stale.append(readme_path)
        if not args.check:
            readme_path.write_text(after, encoding="utf-8", newline="\n")
            print(f"Updated {readme_path.relative_to(root)} from {args.url}")
    if stale and args.check:
        print("GitDiagram flowchart is stale; run scripts/refresh-gitdiagram.py", file=sys.stderr)
        return 1
    if not stale:
        print("GitDiagram flowchart is up to date")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
