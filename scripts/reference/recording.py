#!/usr/bin/env python3
"""Scenario files, and the input recordings of the original program that they become.

The program has a recorder of its own: `IJWIN.EXE -W FILE` writes one, `IJWIN.EXE -R FILE` replays it instead of the
keyboard and the mouse. A recording counts keyboard polls. A level polls once per game step, so a recording places
every key at an exact step, no matter how fast the computer is. The layout is in docs/reference-baseline.md.

A scenario has one command per line; '#' starts a comment.

    about TEXT          what the scenario shows; the first line
    level FILE          start in this level ($LEVEL: the one in the scenario's name); without it the program starts with the intro film and the menu
    begin               presses Space on the loading screen and lets it go; the next poll is step 0 of the level
    play                the next poll is step 0, for a level that starts without a loading screen
    keep PATH           afterwards copies this folder of the game next to the pictures
    down KEY, up KEY    one poll with this key event; several keys of one line change at the same poll
    tap KEY [N]         down, N polls held (default 2), up
    hold KEY N          the same with the number of polls required
    idle N              N polls without a change
    shot NAME           the picture that belongs to the last poll
    ends                the program ends by itself during the polls that follow, for example after a death
    endless             more than enough idle polls, for screens that wait for a key in a loop without a delay

    recording.py SCENARIO OUT.REC       writes the recording
    recording.py --dump FILE.REC        prints one, for example what -W wrote
"""
import pathlib
import struct
import sys

KEYS = {name: (code,) for name, code in {
    "Escape": 0x01, "1": 0x02, "2": 0x03, "3": 0x04, "4": 0x05, "5": 0x06, "6": 0x07, "7": 0x08, "8": 0x09, "9": 0x0A,
    "0": 0x0B, "Backspace": 0x0E, "Tab": 0x0F, "Return": 0x1C, "LCtrl": 0x1D, "LShift": 0x2A, "RShift": 0x36,
    "LAlt": 0x38, "Space": 0x39, **{f"F{n}": 0x3A + n for n in range(1, 11)},
    **dict(zip("QWERTYUIOP", range(0x10, 0x1A))), **dict(zip("ASDFGHJKL", range(0x1E, 0x27))),
    **dict(zip("ZXCVBNM", range(0x2C, 0x33)))}.items()}
KEYS |= {name: (0xE0, code) for name, code in {
    "RCtrl": 0x1D, "RAlt": 0x38, "Home": 0x47, "Up": 0x48, "PageUp": 0x49, "Left": 0x4B, "Right": 0x4D, "End": 0x4F,
    "Down": 0x50, "PageDown": 0x51, "Insert": 0x52, "Delete": 0x53}.items()}
LEVELS = {folder[:3]: f"LEVELS\\{folder[4:]}\\LEVEL.TXT" for folder in r"""
101 1BEACH\BEACH
102 1BEACH\CAVEPOS
103 1BEACH\SHIP
104 1BEACH\BKBEACH
201 2CLIFF\CLIFF
301 3DESERT\DESERT
302 3DESERT\SUBWORLD
303 3DESERT\SCRPTMPL
304 3DESERT\WRATHPK
401 4JUNGLE\JUNGLE
402 4JUNGLE\BURIAL
403 4JUNGLE\SWAMP
501 5TEMPLE\LTEMPLE
502 5TEMPLE\TRAP
601 6NAZI\FACTORY
602 6NAZI\LAB
603 6NAZI\BRIDGE
604 6NAZI\ARCHIVE
701 7DIABLO\MTDIABLO
801 8KEEP\KEEP1
802 8KEEP\KEEP2
803 8KEEP\EBEACH""".split("\n")[1:]}
KEY_MARK, MOUSE_MARK = 0x8888, 0xEEEE
LONGEST = 0xFFFE            # the counters are 16 bit and 0xFFFF means "full" to the recorder


def scan(key, press):
    codes = KEYS[key]
    return bytes(codes[:-1]) + bytes([codes[-1] | (0 if press else 0x80)])


class Scenario:
    def __init__(self, name):
        """name: a file, a scenario of the folder scenarios/, or "level-302" for scenarios/level.txt in that level."""
        self.name = pathlib.Path(name).stem
        template, _, number = self.name.partition("-")
        folder = pathlib.Path(__file__).resolve().parent / "scenarios"
        path = pathlib.Path(name) if name.endswith(".txt") else folder / f"{template if number in LEVELS else name}.txt"
        self.about, self.level = "", ""
        self.ends = False
        self.kept = []
        self.shots = {}         # name: number of the poll whose picture is wanted
        self.step0 = None       # poll of the first step in the level
        self.runs = [[1, b""]]  # [polls, bytes of the keyboard]; the program reads the first one before any poll
        self.polls = 0          # polls 1..polls are defined
        for number, line in enumerate(path.read_text().splitlines(), 1):
            words = line.split("#")[0].split()
            if words:
                try:
                    self.command(words[0], words[1:])
                except (KeyError, ValueError, IndexError) as error:
                    raise SystemExit(f"{path}:{number}: {line.strip()}: {error!r}")

    def add(self, count, data=b""):
        self.polls += count
        while count:
            last = self.runs[-1]
            if last[1] == data and last[0] < LONGEST:
                part = min(count, LONGEST - last[0])
                last[0] += part
            else:
                part = min(count, LONGEST)
                self.runs.append([part, data])
            count -= part

    def command(self, verb, args):
        if verb == "about":
            self.about = " ".join(args)
        elif verb == "level":
            self.level = args[0].replace("$LEVEL", LEVELS.get(self.name[-3:], ""))
        elif verb == "begin":
            self.add(1)
            self.command("tap", ["Space", "0"])
            self.step0 = self.polls + 1
        elif verb == "play":
            self.step0 = self.polls + 1
        elif verb == "keep":
            self.kept.append(args[0])
        elif verb in ("down", "up"):
            self.add(1, b"".join(scan(key, verb == "down") for key in args))
        elif verb in ("tap", "hold"):
            self.add(1, scan(args[0], True))
            self.add(int(args[1]) if len(args) > 1 or verb == "hold" else 2)
            self.add(1, scan(args[0], False))
        elif verb == "idle":
            self.add(int(args[0]))
        elif verb == "ends":
            self.ends = True
        elif verb == "endless":
            for _ in range(2000):
                self.polls += LONGEST
                self.runs.append([LONGEST, b""])
        elif verb == "shot":
            if args[0] in self.shots:
                raise ValueError("used twice")
            self.shots[args[0]] = self.polls
        else:
            raise ValueError("unknown command")

    def recording(self):
        """The bytes of the file. The mouse stays still and its only record lasts for 65535 polls."""
        out = bytearray(struct.pack("<H", len(self.level)) + self.level.encode("ascii"))
        out += struct.pack("<IB", 7, 0) + bytes(128)
        ends = []

        def key_run(run):
            nonlocal out
            out += struct.pack("<HHH", KEY_MARK, run[0], len(run[1])) + run[1]
            ends.append(len(out))
        key_run(self.runs[0])
        out += struct.pack("<II6h", 1, 1, 0, 0, 0, 640, 0, 400)    # what -W writes in a level
        out += struct.pack("<HHHhh", MOUSE_MARK, 0xFFFF, 0, 0, 0)
        for run in self.runs[1:]:
            key_run(run)
        # The program reads ahead of nothing, so the file position names the run and its counter the poll.
        for _ in range(3):      # the replay never reaches the end of the file, where the program would give up
            out += struct.pack("<HHH", KEY_MARK, LONGEST, 0)
            ends.append(len(out))
        starts, first = [], 0
        for run in self.runs + [[LONGEST, b""]] * 3:
            starts.append(first)
            first += run[0]
        self.positions = {end: (start, count) for end, start, count in
                          zip(ends, starts, [run[0] for run in self.runs] + [LONGEST] * 3)}
        # The position after the mouse record belongs to the first run as well.
        mouse_end = ends[0] + 20 + 10
        self.positions[mouse_end] = self.positions[ends[0]]
        return bytes(out)


def dump(path):
    data = pathlib.Path(path).read_bytes()
    size = struct.unpack_from("<H", data)[0]
    print("level", data[2:2 + size].decode("ascii", "replace") or "(menu)")
    offset = 2 + size + 5 + 128
    names = {codes: key for key, codes in KEYS.items()}
    mouse_header = True
    while offset + 6 <= len(data):
        mark, count = struct.unpack_from("<HH", data, offset)
        if mark == KEY_MARK:
            size = struct.unpack_from("<H", data, offset + 4)[0]
            keys = data[offset + 6:offset + 6 + size]
            events, prefix = [], ()
            for code in keys:
                if code == 0xE0:
                    prefix = (code,)
                    continue
                events.append(("down " if code < 0x80 else "up ") + names.get(prefix + (code & 0x7F,), hex(code)))
                prefix = ()
            print(f"{offset:7} keyboard {count:6} polls  {', '.join(events)}")
            offset += 6 + size
            if mouse_header:
                print(f"{offset:7} mouse header", struct.unpack_from("<II6h", data, offset))
                offset, mouse_header = offset + 20, False
        elif mark == MOUSE_MARK:
            print(f"{offset:7} mouse    {count:6} polls  buttons %d move %d %d" % struct.unpack_from("<Hhh", data, offset + 4))
            offset += 10
        else:
            raise SystemExit(f"unknown record {mark:#x} at {offset}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    if sys.argv[1] == "--dump":
        dump(sys.argv[2])
    else:
        pathlib.Path(sys.argv[2]).write_bytes(Scenario(sys.argv[1]).recording())
