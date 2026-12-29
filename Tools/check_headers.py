#!/usr/bin/env python3
"""Static checks of the plugin that need no engine (CI runs them on every push).

    python3 Tools/check_headers.py

  - every C++ and C# file outside Source/ThirdParty starts with the MIT copyright line;
  - no header under a module's Public/ includes a std or nodelang/ header or names std:: (the API is Unreal types only);
  - in a header with a .generated.h include, that include is the last one;
  - the descriptor has its user-facing fields, and its VersionName heads CHANGELOG.md with a date;
  - every relative link in a Markdown file outside Source/ThirdParty resolves.

Exit codes: 0 clean; 1 a finding (each printed as path:line: message).
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COPYRIGHT = "// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE."
STD_HEADER = re.compile(r'#include\s*[<"](nodelang/|(string|vector|map|memory|optional|algorithm|cstdint|utility)>)')
FIELDS = ("Version", "VersionName", "FriendlyName", "Description", "Category", "CreatedBy", "CreatedByURL", "DocsURL",
          "SupportURL")
LINK = re.compile(r"\]\(([^)#\s]+)(#[^)]*)?\)")


def own_files(*patterns):
    for pattern in patterns:
        for path in sorted(ROOT.rglob(pattern)):
            rel = path.relative_to(ROOT)
            if rel.parts[:2] == ("Source", "ThirdParty") and path.name != "NodeLangLibrary.Build.cs":
                continue
            if rel.parts[0] in ("Binaries", "Intermediate", "Saved", ".git") or "node_modules" in rel.parts:
                continue
            yield path, rel


def check_sources(found):
    for path, rel in own_files("*.h", "*.cpp", "*.cs"):
        lines = path.read_text(encoding="utf-8").splitlines()
        if not lines or lines[0] != COPYRIGHT:
            found.append(f"{rel}:1: missing the copyright line")
        includes = [i for i, line in enumerate(lines) if line.startswith("#include")]
        generated = [i for i in includes if lines[i].rstrip().endswith('.generated.h"')]
        if generated and generated[-1] != includes[-1]:
            found.append(f"{rel}:{generated[-1] + 1}: .generated.h is not the last include")
        if "Public" in rel.parts and path.suffix == ".h":
            for number, line in enumerate(lines, 1):
                if STD_HEADER.search(line) or re.search(r"\bstd::", line.split("//")[0]):
                    found.append(f"{rel}:{number}: std or nodelang type in a public header")


def check_descriptor(found):
    descriptor = json.loads((ROOT / "UnrealNodeLang.uplugin").read_text(encoding="utf-8"))
    missing = [key for key in FIELDS if not descriptor.get(key)]
    if missing:
        found.append(f"UnrealNodeLang.uplugin:1: missing {', '.join(missing)}")
    heading = next((l for l in (ROOT / "CHANGELOG.md").read_text(encoding="utf-8").splitlines() if l.startswith("## ")), "")
    if not re.fullmatch(rf"## {re.escape(str(descriptor.get('VersionName')))} — \d{{4}}-\d\d-\d\d", heading):
        found.append(f"CHANGELOG.md:1: the first heading '{heading}' is not '## {descriptor.get('VersionName')} — <date>'")


def check_links(found):
    for path, rel in own_files("*.md"):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            for target, _ in LINK.findall(line):
                if "://" in target or target.startswith("mailto:"):
                    continue
                if not (path.parent / target).exists():
                    found.append(f"{rel}:{number}: broken link {target}")


def main():
    found = []
    check_sources(found)
    check_descriptor(found)
    check_links(found)
    for line in found:
        print(line)
    print(f"check_headers: {len(found)} finding(s)")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
