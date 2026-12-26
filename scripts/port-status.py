#!/usr/bin/env python3
"""Writes the counts of docs/port-status.md: how much of the game is our own source, and how much of it is proven.

  scripts/port-status.py INVENTORY [LOG...]
INVENTORY has one line per function of the original: address, name, size=N, callers=... (docs/engine-analysis.md).
A comment "Goes with them: ADDRESS..." in the sources names helpers that nothing original calls any more; the inventory's callers must
confirm it. "Never needed: ..." names functions that the port does without, and why. Each LOG is the output of a run with IJH_PORT=compare; its
"port check" lines are the proof. Functions that start and end devices cannot run twice; they are counted on their own.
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
    native, gone, needless, apart = {}, set(), set(), set()
    for path in sorted((ROOT / "src/port").glob("*.cpp")):
        for m in re.finditer(r"\.where = (0x[0-9a-f]+), \.name = \"([^\"]+)\"", path.read_text()):
            native[int(m[1], 16)] = (m[2], path.relative_to(ROOT))
        for m in re.finditer(r"\.where = (0x[0-9a-f]+)(?:(?!\.where = ).)*?\.prove = &?(?:trial::pass\w*|not_compared)", path.read_text(), re.S):
            apart.add(int(m[1], 16))
        for m in re.finditer(r"\{(0x[0-9a-f]+), \"([^\"]+)\", \w+\}", path.read_text()):  # the short list in messages.cpp
            if path.name == "messages.cpp" and (a := int(m[1], 16)) < RUNTIME:
                native[a] = (m[2], path.relative_to(ROOT))
                apart.add(a)
        for m in re.finditer(r"// Never needed:.*(?:\n\s*// (?!Goes with them).*)*", path.read_text()):
            needless |= {int(a, 16) for a in re.findall(r"0x4[0-9a-f]{5}", m[0])}
        for m in re.finditer(r"// Goes with them:((?: 0x[0-9a-f]+|\s*//)+)", path.read_text()):
            gone |= {int(a, 16) for a in re.findall(r"0x[0-9a-f]+", m[1])}
    needless = {a for a in needless - gone - set(native) if a < RUNTIME}
    for a in sorted(gone):
        if left := callers.get(a, set()) - set(native) - gone - needless:
            sys.exit(f"{a:#x} is still called by " + ", ".join(map(hex, sorted(left))))
    proof, shown = {}, {}  # shown: proven by the comparison of another function
    for log in sys.argv[2:]:
        for m in re.finditer(r"port check: (0x[0-9a-f]+) .*?: \d+ calls, (\d+) compared, (\d+) different", Path(log).read_text()):
            compared, different = proof.get(int(m[1], 16), (0, 0))
            proof[int(m[1], 16)] = compared + int(m[2]), different + int(m[3])
        for m in re.finditer(r"port check: (0x[0-9a-f]+) .*?: (\d+) calls, shown by (0x[0-9a-f]+)", Path(log).read_text()):
            shown[int(m[1], 16)] = int(m[3], 16)
    # The inventory does not know functions that are only reached through pointers. One that is dealt with counts up to the next.
    known = set(native) | gone | needless
    for a in sorted(known - set(sizes)):
        sizes[a] = min(b for b in [*sizes, *known, RUNTIME] if b > a) - a
    game = {a: n for a, n in sizes.items() if a < RUNTIME}
    starts = sorted(game)
    gaps = sum(gap for a, b in zip(starts, starts[1:]) if (gap := b - a - game[a]) > 24)  # less is alignment
    total = sum(game.values()) + gaps
    equal = lambda a: proof.get(a, (0, 1))[0] and not proof[a][1]
    proven = [a for a in native if a not in apart and equal(shown.get(a, a))]
    row = lambda name, part: f"| {name} | {len(part)} | {sum(sizes[a] for a in part)} | {100 * sum(sizes[a] for a in part) / total:.1f} % |"
    lines = [BEGIN, "| | Functions | Bytes of original code | Share |", "|---|---|---|---|",
             f"| In scope: the game itself | {len(game)} and more | {total} | 100.0 % |", row("Rewritten", native), row("Proven equal", proven),
             row("In use, but not compared: devices, messages, end after an error", apart),
             row("Not needed any more: helpers of these", gone), row("Never needed", needless),
             row("Still original", [a for a in game if a not in native and a not in gone and a not in needless]),
             f"| Between them: functions reached only through pointers, and tables | not counted yet | {gaps} | {100 * gaps / total:.1f} % |", "",
             f"The {len(sizes) - len(game)} functions of the C runtime are not rewritten; our own libraries take their place.", "",
             "| Address | Function | Source | Comparisons | Different |", "|---|---|---|---|---|"]
    for a, (name, path) in sorted(native.items()):
        compared, different = ("only used", "-") if a in apart else (f"shown by `{shown[a]:#x}`", "-") if a in shown else proof.get(a, ("not run", "-"))
        lines.append(f"| `{a:#x}` | {name} | `{path}` | {compared} | {different} |")
    file = ROOT / "docs/port-status.md"
    text = file.read_text()
    file.write_text(text[:text.index(BEGIN)] + "\n".join(lines + [END]) + text[text.index(END) + len(END):])
    print("\n".join(lines[1:12]))


if __name__ == "__main__":
    main()
