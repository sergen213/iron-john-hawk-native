#!/usr/bin/env python3
"""Writes the counts of docs/port-status.md: how much of the game is our own source, and how much of it is proven.

  scripts/port-status.py INVENTORY [LOG...]
INVENTORY has one line per function of the original: address, name, size=N, callers=... (docs/engine-analysis.md).
A comment "Goes with them: ADDRESS..." in the sources names helpers that nothing original calls any more; the inventory's callers must
confirm it. Each LOG is the output of a run with IJH_PORT=compare; its "port check" lines are the proof.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
RUNTIME = 0x432000  # from here on: the C runtime of the Watcom compiler, replaced by our own libraries
BEGIN, END = "<!-- counts: scripts/port-status.py -->", "<!-- end of counts -->"


def main():
    sizes, callers = {}, {}
    for line in Path(sys.argv[1]).read_text().splitlines():
        if m := re.match(r"([0-9a-f]{8}) \S+ size=(\d+)(?: .*callers=(\S*))?", line):
            sizes[int(m[1], 16)] = int(m[2])
            callers[int(m[1], 16)] = {int(a, 16) for a in re.findall(r"[0-9a-f]{8}", m[3] or "")}
    native, gone = {}, set()
    for path in sorted((ROOT / "src/port").glob("*.cpp")):
        for m in re.finditer(r"\.where = (0x[0-9a-f]+), \.name = \"([^\"]+)\"", path.read_text()):
            native[int(m[1], 16)] = (m[2], path.relative_to(ROOT))
        for m in re.finditer(r"// Goes with them:((?: 0x[0-9a-f]+|\s*//)+)", path.read_text()):
            gone |= {int(a, 16) for a in re.findall(r"0x[0-9a-f]+", m[1])}
    for a in sorted(gone):
        if left := callers[a] - set(native) - gone:
            sys.exit(f"{a:#x} is still called by " + ", ".join(map(hex, sorted(left))))
    proof, shown = {}, {}  # shown: proven by the comparison of another function
    for log in sys.argv[2:]:
        for m in re.finditer(r"port check: (0x[0-9a-f]+) .*?: \d+ calls, (\d+) compared, (\d+) different", Path(log).read_text()):
            compared, different = proof.get(int(m[1], 16), (0, 0))
            proof[int(m[1], 16)] = compared + int(m[2]), different + int(m[3])
        for m in re.finditer(r"port check: (0x[0-9a-f]+) .*?: (\d+) calls, shown by (0x[0-9a-f]+)", Path(log).read_text()):
            shown[int(m[1], 16)] = int(m[3], 16)
    # The inventory does not know functions that are only reached through pointers. A rewritten one of them counts up to the next.
    for a in sorted(set(native) - set(sizes)):
        sizes[a] = min(b for b in [*sizes, *native, RUNTIME] if b > a) - a
    game = {a: n for a, n in sizes.items() if a < RUNTIME}
    starts = sorted(game)
    gaps = sum(gap for a, b in zip(starts, starts[1:]) if (gap := b - a - game[a]) > 24)  # less is alignment
    total = sum(game.values()) + gaps
    equal = lambda a: proof.get(a, (0, 1))[0] and not proof[a][1]
    proven = [a for a in native if equal(shown.get(a, a))]
    row = lambda name, part: f"| {name} | {len(part)} | {sum(sizes[a] for a in part)} | {100 * sum(sizes[a] for a in part) / total:.1f} % |"
    lines = [BEGIN, "| | Functions | Bytes of original code | Share |", "|---|---|---|---|",
             f"| In scope: the game itself | {len(game)} and more | {total} | 100.0 % |", row("Rewritten", native), row("Proven equal", proven),
             row("Not needed any more: helpers of these", gone),
             row("Still original", [a for a in game if a not in native and a not in gone]),
             f"| Between them: functions reached only through pointers, and tables | not counted yet | {gaps} | {100 * gaps / total:.1f} % |", "",
             f"The {len(sizes) - len(game)} functions of the C runtime are not rewritten; our own libraries take their place.", "",
             "| Address | Function | Source | Comparisons | Different |", "|---|---|---|---|---|"]
    for a, (name, path) in sorted(native.items()):
        compared, different = (f"shown by `{shown[a]:#x}`", "-") if a in shown else proof.get(a, ("not run", "-"))
        lines.append(f"| `{a:#x}` | {name} | `{path}` | {compared} | {different} |")
    file = ROOT / "docs/port-status.md"
    text = file.read_text()
    file.write_text(text[:text.index(BEGIN)] + "\n".join(lines + [END]) + text[text.index(END) + len(END):])
    print("\n".join(lines[1:10]))


if __name__ == "__main__":
    main()
