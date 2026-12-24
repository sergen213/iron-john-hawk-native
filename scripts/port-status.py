#!/usr/bin/env python3
"""Writes the counts of docs/port-status.md: how much of the game is our own source, and how much of it is proven.

  scripts/port-status.py INVENTORY [LOG...]
INVENTORY has one line per function of the original: address, name, size=N, callers=... (docs/engine-analysis.md).
Each LOG is the output of a run with IJH_PORT=compare; its "port check" lines are the proof.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
RUNTIME = 0x432000  # from here on: the C runtime of the Watcom compiler, replaced by our own libraries
BEGIN, END = "<!-- counts: scripts/port-status.py -->", "<!-- end of counts -->"


def main():
    sizes = {}
    for line in Path(sys.argv[1]).read_text().splitlines():
        if m := re.match(r"([0-9a-f]{8}) \S+ size=(\d+)", line):
            sizes[int(m[1], 16)] = int(m[2])
    game = {a: n for a, n in sizes.items() if a < RUNTIME}
    native = {}
    for path in sorted((ROOT / "src/port").glob("*.cpp")):
        for m in re.finditer(r"\.where = (0x[0-9a-f]+), \.name = \"([^\"]+)\"", path.read_text()):
            native[int(m[1], 16)] = (m[2], path.relative_to(ROOT))
    proof = {}
    for log in sys.argv[2:]:
        for m in re.finditer(r"port check: (0x[0-9a-f]+) .*?: \d+ calls, (\d+) compared, (\d+) different", Path(log).read_text()):
            compared, different = proof.get(int(m[1], 16), (0, 0))
            proof[int(m[1], 16)] = compared + int(m[2]), different + int(m[3])
    if unknown := set(native) - set(game):
        sys.exit("not in the inventory: " + ", ".join(map(hex, sorted(unknown))))
    proven = [a for a in native if proof.get(a, (0, 1))[0] and not proof[a][1]]
    row = lambda name, part: f"| {name} | {len(part)} | {sum(sizes[a] for a in part)} | {100 * sum(sizes[a] for a in part) / sum(game.values()):.1f} % |"
    lines = [BEGIN, "| | Functions | Bytes of original code | Share |", "|---|---|---|---|",
             row("In scope: the game itself", game), row("Rewritten", native), row("Proven equal", proven),
             row("Still original", [a for a in game if a not in native]), "",
             f"The {len(sizes) - len(game)} functions of the C runtime are not rewritten; our own libraries take their place.", "",
             "| Address | Function | Source | Comparisons | Different |", "|---|---|---|---|---|"]
    for a, (name, path) in sorted(native.items()):
        compared, different = proof.get(a, ("not run", "-"))
        lines.append(f"| `{a:#x}` | {name} | `{path}` | {compared} | {different} |")
    file = ROOT / "docs/port-status.md"
    text = file.read_text()
    file.write_text(text[:text.index(BEGIN)] + "\n".join(lines + [END]) + text[text.index(END) + len(END):])
    print("\n".join(lines[1:8]))


if __name__ == "__main__":
    main()
