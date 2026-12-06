#!/usr/bin/env python3
"""Emit an mcpp-index Form A descriptor for a Lume release archive.

The package archive ships the native mcpp.toml, so the index entry only names
the archive, its SHA-256, the namespace, and the autoupdate pattern. Keeping
this generator in-tree lets CI run the same descriptor lint and xpkg parse that
the index runs before a pull request.
"""

import argparse
import hashlib
import tomllib
from pathlib import Path


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--tarball", type=Path, required=True)
    parser.add_argument("--asset", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    package = tomllib.loads(args.manifest.read_text(encoding="utf-8"))["package"]
    name = package["name"]
    namespace = package["namespace"]
    version = package["version"]
    repo = package["repo"].rstrip("/")
    description = package["description"]
    license_id = package["license"]

    asset = args.asset
    url = f"{repo}/releases/download/v{version}/{asset}"
    autoupdate_asset = asset.replace(version, "${version}")
    digest = sha256(args.tarball)

    text = f"""-- Form A: the release archive contains the native Lume manifest.
package = {{
    spec = "1",
    namespace = "{namespace}",
    name = "{name}",
    description = "{description}",
    licenses = {{"{license_id}"}},
    repo = "{repo}",
    type = "package",

    extensions = {{
        autoupdate = {{
            tag = "v${{version}}",
            url = "{repo}/releases/download/v${{version}}/{autoupdate_asset}",
        }},
    }},

    xpm = {{
        linux   = {{
        ['{version}'] = {{ url = "{url}", sha256 = "{digest}" }},
        }},
        macosx  = {{ ref = "linux" }},
        windows = {{ ref = "linux" }},
    }},

    mcpp = "*/mcpp.toml",
}}
"""
    args.output.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {args.output} ({namespace}.{name} {version})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
