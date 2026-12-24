#!/usr/bin/env python3
"""Every relative link in our Markdown files leads to a file, and every #section to a heading, as GitHub names them."""
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[2]
FENCE = re.compile(r"^(```|~~~).*?^\1", re.M | re.S)


def anchors(text):
    found, seen = set(), {}
    for title in re.findall(r"^#{1,6}\s+(.+?)\s*#*$", FENCE.sub("", text), re.M):
        title = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", title).lower()
        name = re.sub(r"[^\w\- ]", "", title).replace(" ", "-")
        count = seen.get(name, 0)
        seen[name] = count + 1
        found.add(f"{name}-{count}" if count else name)
    return found


def main():
    listed = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "*.md"],
                            cwd=ROOT, check=True, capture_output=True, text=True).stdout
    files = [ROOT / name for name in sorted(set(listed.split("\0"))) if name and (ROOT / name).is_file()]
    bad = []
    for file in files:
        text = re.sub(r"`[^`\n]*`", "", FENCE.sub("", file.read_text(encoding="utf-8")))
        for link in re.findall(r"\]\(<?([^)\s>]+)>?[^)]*\)", text):
            if re.match(r"[a-z][a-z0-9+.-]*:", link, re.I):
                continue
            path, _, section = unquote(link).partition("#")
            target = (file.parent / path).resolve() if path else file
            if not target.exists():
                bad.append(f"{file.relative_to(ROOT)}: {link}: no such file")
            elif section and target.suffix == ".md" and section not in anchors(target.read_text(encoding="utf-8")):
                bad.append(f"{file.relative_to(ROOT)}: {link}: no such section")
    print(*bad, sep="\n", end="\n" if bad else "")
    print(f"{len(files)} files, {len(bad)} broken links")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
