#!/usr/bin/env python3
"""Compares pictures, and game states when there are any, of the reference and of ijh-native.

    compare-shots.py REFERENCE NATIVE       two folders with equally named pictures, with traces or without
    compare-shots.py CAPTURE...             capture folders of scripts/reference/run.sh, each with wine/ and ours/

Pictures are compared as the RGB565 values that the game draws, so the way a screen widens them to 24 bits is no
difference. For every picture: share of different pixels, their box, structural similarity (1 = equal; mean over 8x8
windows of the brightness) and the share per region. A trace compares every step: the random generator, the camera and
every field of every object that a saved game holds. The exit status is 1 when anything differs.
"""
import pathlib
import sys

import numpy
from PIL import Image

def rgb565(path):
    picture = numpy.asarray(Image.open(path).convert("RGB")).astype(numpy.uint16)
    return numpy.stack([picture[:, :, 0] >> 3, picture[:, :, 1] >> 2, picture[:, :, 2] >> 3], axis=2)


def similarity(a, b, size=8):
    """Structural similarity of two pictures with values 0..1."""
    def mean(x):
        total = numpy.pad(x, ((1, 0), (1, 0))).cumsum(0).cumsum(1)
        return (total[size:, size:] - total[:-size, size:] - total[size:, :-size] + total[:-size, :-size]) / size ** 2
    ma, mb = mean(a), mean(b)
    va, vb, cov = mean(a * a) - ma * ma, mean(b * b) - mb * mb, mean(a * b) - ma * mb
    c1, c2 = 0.01 ** 2, 0.03 ** 2
    return float(((2 * ma * mb + c1) * (2 * cov + c2) / ((ma * ma + mb * mb + c1) * (va + vb + c2))).mean())


def compare_pictures(reference, native):
    equal = True
    for a in sorted(reference.glob("*.png"), key=lambda p: p.stat().st_mtime):
        if a.stem == "failed":
            continue
        b = native / a.name
        if not b.exists():
            print(f"  {a.stem:20} FAIL  missing")
            equal = False
            continue
        x, y = rgb565(a), rgb565(b)
        if x.shape != y.shape:
            print(f"  {a.stem:20} FAIL  size {x.shape[1::-1]} and {y.shape[1::-1]}")
            equal = False
            continue
        different = (x != y).any(axis=2)
        if not different.any():
            print(f"  {a.stem:20} PASS  every pixel equal")
            continue
        equal = False
        rows, columns = numpy.where(different)
        light = [(p / (31, 63, 31)) @ (0.299, 0.587, 0.114) for p in (x, y)]
        step = numpy.abs(x.astype(int) * (2, 1, 2) - y.astype(int) * (2, 1, 2)).max()
        print(f"  {a.stem:20} FAIL  {100 * different.mean():.3f} % of the pixels, box {columns.min()},{rows.min()} - "
              f"{columns.max()},{rows.max()}, largest step {step}/63, SSIM {similarity(*light):.5f}")
        height, width = different.shape
        thirds = [f"{100 * different[height * r // 3:height * (r + 1) // 3, width * c // 3:width * (c + 1) // 3].mean():.1f}"
                  for r in range(3) for c in range(3)]
        print(f"  {'':20}       per ninth of the screen, % : {' '.join(thirds)}")
    return equal


def field(index):
    """Offset in the object of the byte at this index of a trace."""
    saved = [(0, 4), (4, 4), (8, 4), (0xC, 8), (0x14, 8), (0x1C, 8), (0x24, 0x36), (0x5A, 0x10), (0x6A, 0x15A), (0x1A0, 6),
             (0x200, 8), (0x40B, 0x11), (0x41C, 2), (0x42E, 10)]
    offsets = sorted({o for start, size in saved for o in range(start, start + size)})
    return offsets[index]


def compare_traces(reference, native):
    a, b = (numpy.load(folder / "trace.npz") for folder in (reference, native))
    rows = [{row[0]: row for row in trace["rows"].tolist()} for trace in (a, b)]
    steps = sorted(rows[0].keys() & rows[1].keys())
    if not steps:
        print("  trace                FAIL  no common step")
        return False
    problems = {}
    for step in steps:
        x, y = rows[0][step], rows[1][step]
        for name, column in (("random generator", 1), ("camera", 2), ("camera", 3)):
            if x[column] != y[column]:
                problems.setdefault(name, []).append((step, f"{x[column]:#x} and {y[column]:#x}"))
        p, q = a[f"o{step}"], b[f"o{step}"]
        if p.shape != q.shape or (p[:, 0] != q[:, 0]).any():
            problems.setdefault("set of objects", []).append(
                (step, f"only one side has {sorted(set(p[:, 0].tolist()) ^ set(q[:, 0].tolist()))}"))
        elif (p != q).any():
            row, column = numpy.argwhere(p != q)[0]
            problems.setdefault("objects", []).append(
                (step, f"object {p[row, 0]} +{field(column - 1):#x}, {len(set(numpy.argwhere(p != q)[:, 0]))} objects"))
    text = f"steps {steps[0]}..{steps[-1]} ({len(steps)} seen by both)"
    if not problems:
        print(f"  {'trace':20} PASS  {text}: random generator, camera and objects equal")
        return True
    print(f"  {'trace':20} FAIL  {text}")
    for name, found in problems.items():
        print(f"  {'':20}       {name}: {len(found)} steps differ, first {found[0][0]}: {found[0][1]}")
    return False


def compare_files(reference, native):
    """Files that both programs wrote, for example saved games."""
    equal = True
    for a in sorted(p for p in reference.rglob("*") if p.is_file() and p.parent != reference):
        name = a.relative_to(reference)
        b = native / name
        if not b.exists():
            print(f"  {str(name):20} FAIL  missing")
            equal = False
            continue
        x, y = a.read_bytes(), b.read_bytes()
        found = [i for i, (p, q) in enumerate(zip(x, y)) if p != q]
        if x == y:
            print(f"  {str(name):20} PASS  {len(x)} bytes equal")
        else:
            equal = False
            print(f"  {str(name):20} FAIL  {len(x)} and {len(y)} bytes, {len(found)} differ"
                  + (f", first at {found[0]:#x}" if found else ""))
    return equal


def main():
    folders = [pathlib.Path(argument) for argument in sys.argv[1:]]
    if not folders:
        raise SystemExit(__doc__)
    if len(folders) == 2 and not (folders[0] / "wine").is_dir():
        equal = compare_pictures(*folders)
        if all((folder / "trace.npz").exists() for folder in folders):
            equal = compare_traces(*folders) and equal
        return 0 if equal else 1
    status = 0
    for folder in folders:
        print(folder.name)
        sides = folder / "wine", folder / "ours"
        if not all(side.is_dir() for side in sides):
            print("  UNVERIFIED  one side was not captured")
            status = 1
            continue
        if not compare_pictures(*sides):
            status = 1
        if all((side / "trace.npz").exists() for side in sides) and not compare_traces(*sides):
            status = 1
        if not compare_files(*sides):
            status = 1
    return status


sys.exit(main())
