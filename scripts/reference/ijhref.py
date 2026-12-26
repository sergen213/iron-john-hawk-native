#!/usr/bin/env python3
"""Replays scenarios in the original program under Wine or in ijh-reference, and takes pictures at exact game steps.

Run through run.sh. Both programs keep the game's data at the same addresses, so one driver reads both. It never writes
to their memory. A hardware breakpoint stops the game each time before it polls the keyboard, which is once per step. The
driver finds its place through the position in the recording, reads the game's state and, at a "shot", takes the picture.

Output below .local/Reference/captures/<scenario>/<wine|ours>/: NAME.png, run.json, trace.npz.
"""
import argparse
import ctypes
import json
import os
import pathlib
import shutil
import signal
import struct
import subprocess
import sys
import time

import numpy
from PIL import Image

from recording import Scenario

ROOT = pathlib.Path(__file__).resolve().parents[2]
BASE = ROOT / ".local/Reference"
RECORDING = "REPLAY.REC"
# Addresses in IJWIN.EXE (sha256 6dd5cd80...).
POLL = 0x40ADD4             # the function that polls the keyboard once
KEYS_LEFT = 0x468EEC        # u16: polls left of the current keyboard record
REPLAYING = 0x468EEF        # u8
RECORD_FILE = 0x44F168      # its file object; +0x238 is the position
THREAD_DATA = 0x5130E4      # C library; +0xC is the state of rand()
CAMERA_Y, CAMERA_X = 0x512424, 0x512428
OBJECTS, OBJECT_SIZE, OBJECT_COUNT = 0x47D6E8, 0x43C, 0x100
# What a saved game holds of an object (0x40cc6c); the rest are pointers and scratch values.
SAVED = [(0, 4), (4, 4), (8, 4), (0xC, 8), (0x14, 8), (0x1C, 8), (0x24, 0x36), (0x5A, 0x10), (0x6A, 0x15A), (0x1A0, 6),
         (0x200, 8), (0x40B, 0x11), (0x41C, 2), (0x42E, 10)]
MASK = numpy.zeros(OBJECT_SIZE, bool)
for start, size in SAVED:
    MASK[start:start + size] = True

PTRACE_PEEKUSER, PTRACE_POKEUSER, PTRACE_CONT, PTRACE_SEIZE, PTRACE_INTERRUPT = 3, 6, 7, 0x4206, 0x4207
DEBUG_REGISTERS = 848       # offsetof(struct user, u_debugreg)
WALL = 0x40000000
LIBC = ctypes.CDLL(None, use_errno=True)
LIBC.ptrace.restype = ctypes.c_long
LIBC.ptrace.argtypes = [ctypes.c_long, ctypes.c_long, ctypes.c_void_p, ctypes.c_void_p]


def ptrace(request, thread, address=0, data=0):
    value = ctypes.c_long()
    if request == PTRACE_PEEKUSER:      # the system call stores the value, the C library returns it
        ctypes.set_errno(0)
        value.value = LIBC.ptrace(request, thread, address, 0)
        failed = ctypes.get_errno() != 0
    else:
        failed = LIBC.ptrace(request, thread, address, data) == -1
    if failed:
        raise OSError(ctypes.get_errno(), os.strerror(ctypes.get_errno()))
    return value.value


class Program:
    """A running copy of the game: process, memory, replay position."""

    def __init__(self, scenario, out):
        self.scenario, self.out = scenario, out
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
        self.process = self.pid = self.memory = None
        self.log, self.pictures = [], {}
        self.started = time.monotonic()
        # Wine's processes detach from us; adopt them so that ptrace_scope=1 still lets us read their memory.
        LIBC.prctl(36, 1, 0, 0, 0)

    def note(self, **fields):
        fields = {"t": round(time.monotonic() - self.started, 3), **fields}
        self.log.append(fields)
        print(json.dumps(fields), flush=True)

    def peek(self, address, size=4):
        return os.pread(self.memory, size, address)

    def u32(self, address):
        return struct.unpack("<I", self.peek(address))[0]

    def alive(self):
        try:
            state = pathlib.Path(f"/proc/{self.pid}/stat").read_text().rsplit(")", 1)[1].split()[0]
            return state not in "ZX"
        except OSError:
            return False

    def attach(self):
        self.memory = os.open(f"/proc/{self.pid}/mem", os.O_RDONLY)
        self.note(event="process", pid=self.pid)

    # stopping at the poll ------------------------------------------------------------------------------------------
    def watch(self):
        """Arms a hardware breakpoint on the keyboard poll in every thread; the program's code is not changed."""
        for entry in pathlib.Path(f"/proc/{self.pid}/task").iterdir():
            thread = int(entry.name)
            try:
                ptrace(PTRACE_SEIZE, thread)
                ptrace(PTRACE_INTERRUPT, thread)
                os.waitpid(thread, WALL)
                ptrace(PTRACE_POKEUSER, thread, DEBUG_REGISTERS, POLL)
                ptrace(PTRACE_POKEUSER, thread, DEBUG_REGISTERS + 7 * 8, 1)     # register 0, execution
                ptrace(PTRACE_CONT, thread)
            except OSError as error:
                self.note(event="not-watched", thread=thread, error=str(error))

    def next_stop(self, end):
        """The thread that is about to poll the keyboard, None at the end of the program or of the time."""
        while time.monotonic() < end:
            try:
                thread, status = os.waitpid(-1, WALL | os.WNOHANG)
            except ChildProcessError:
                return None
            if not thread:
                if self.poll() is None and not self.replaying():
                    return None
                time.sleep(0.00005)
                continue
            if not os.WIFSTOPPED(status):
                if thread == self.pid:
                    return None
                continue
            stopped, event = os.WSTOPSIG(status), status >> 16
            if stopped == signal.SIGTRAP and not event:
                if ptrace(PTRACE_PEEKUSER, thread, DEBUG_REGISTERS + 6 * 8) & 1:
                    ptrace(PTRACE_POKEUSER, thread, DEBUG_REGISTERS + 6 * 8, 0)
                    return thread
            try:
                ptrace(PTRACE_CONT, thread, 0, 0 if event else stopped)
            except OSError:     # it ended meanwhile
                pass
        return None

    def kill(self):
        """Ends the program and takes the exit status of every watched thread, without which it would stay a zombie."""
        if self.alive():
            os.kill(self.pid, signal.SIGKILL)
        end = time.monotonic() + 10
        while time.monotonic() < end and pathlib.Path(f"/proc/{self.pid}").exists():
            try:
                if not os.waitpid(-1, WALL | os.WNOHANG)[0]:
                    time.sleep(0.001)
            except ChildProcessError:
                return

    def replaying(self):
        """False a second after the replay was closed, which the program does before it ends."""
        if self.peek(REPLAYING, 1) == b"\1":
            self.heard = time.monotonic()
        return time.monotonic() - self.heard < 1

    def poll(self):
        """Number of the last keyboard poll, or None while nothing is replayed."""
        try:
            if self.peek(REPLAYING, 1) != b"\1":
                return None
            file = self.u32(RECORD_FILE)
            if not file:
                return None
            left = self.peek(KEYS_LEFT, 2)
            position = self.u32(file + 0x238)
            if self.peek(KEYS_LEFT, 2) != left:
                return None
        except (OSError, struct.error):
            return None
        run = self.scenario.positions.get(position)
        return run and run[0] + run[1] - struct.unpack("<H", left)[0]

    def step(self, number):
        """Step of the level that belongs to a poll, None before the level."""
        first = self.scenario.step0
        return None if number is None or first is None or number < first else number - first

    def state(self):
        """Random generator, camera and objects."""
        thread = self.u32(THREAD_DATA)
        y, x = struct.unpack("<ii", self.peek(CAMERA_Y, 8))
        return self.u32(thread + 0xC) if thread else 0, x, y, self.peek(OBJECTS, OBJECT_SIZE * OBJECT_COUNT)

    def cpu_seconds(self):
        fields = pathlib.Path(f"/proc/{self.pid}/stat").read_text().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")

    def run(self, timeout):
        """Follows the replay to its last command. The program stops each time before it polls the keyboard: then the poll
        before it is finished, its picture is on the screen and the game's state is the result."""
        scenario = self.scenario
        wanted = {}
        for name, number in scenario.shots.items():
            wanted.setdefault(number, []).append(name)
        endless = any(run[0] == 0xFFFE for run in scenario.runs)
        last = max(wanted, default=0) if endless else scenario.polls
        end = time.monotonic() + timeout
        while self.poll() is None:
            if time.monotonic() > end or not self.alive():
                self.note(event="failed", error="the replay did not start")
                return False
            time.sleep(0.001)
            os.close(self.memory)       # opened in the moment before exec it would show the old memory for ever
            self.memory = os.open(f"/proc/{self.pid}/mem", os.O_RDONLY)
        self.heard = time.monotonic()
        self.watch()
        rows, objects, when, cpu, complete = [], {}, [], None, True
        while (thread := self.next_stop(end)) is not None:
            number, now = self.poll(), time.monotonic()
            if not when:
                self.note(event="replay", poll=number)
            when.append((number, now))
            step = self.step(number)
            if step is not None:
                cpu = cpu or (now, self.cpu_seconds())
                self.keep(step, now, self.state(), rows, objects)
            for name in wanted.pop(number, []):
                self.shot(name)
                self.note(event="shot", name=name, poll=number, step=step)
            ptrace(PTRACE_CONT, thread)
            if number >= last:
                break
        else:
            self.note(event="failed" if time.monotonic() > end else "ended", poll=when and when[-1][0])
            complete = scenario.ends and not wanted
        self.timing(when, cpu)
        if rows:
            numpy.savez_compressed(self.out / "trace.npz", rows=numpy.array(rows, numpy.int64), **objects)
        return complete

    @staticmethod
    def keep(step, since, state, rows, objects):
        table = numpy.frombuffer(state[3], numpy.uint8).reshape(OBJECT_COUNT, OBJECT_SIZE)
        used = numpy.flatnonzero(table[:, :4].any(axis=1))
        rows.append((step, *state[:3], round(since * 1e6)))
        objects[f"o{step}"] = numpy.concatenate([used[:, None].astype(numpy.uint8), table[used][:, MASK]], axis=1)

    def timing(self, when, cpu):
        result = {}
        steps = [(number, at) for number, at in when if (self.step(number) or 0) >= 5] or when
        if len(steps) > 20:
            gaps = numpy.diff([at for _, at in steps]) * 1000
            result = {"polls": steps[-1][0] - steps[0][0], "seen": len(steps) - 1,
                      "per_second": round((steps[-1][0] - steps[0][0]) / (steps[-1][1] - steps[0][1]), 3),
                      "gap_ms": {"min": round(gaps.min(), 1), "median": round(float(numpy.median(gaps)), 1),
                                 "p99": round(float(numpy.percentile(gaps, 99)), 1), "max": round(gaps.max(), 1)}}
        if cpu and self.alive():
            result["cpu_percent"] = round(100 * (self.cpu_seconds() - cpu[1]) / (time.monotonic() - cpu[0]), 1)
        self.note(event="timing", **result)

    def finish(self):
        for name, picture in self.pictures.items():
            Image.fromarray(picture).save(self.out / f"{name}.png")
        for path in self.scenario.kept:
            for root in self.roots:
                if (root / path).is_dir():
                    shutil.copytree(root / path, self.out / path)
        (self.out / "run.json").write_text(json.dumps({"scenario": self.scenario.name, "about": self.scenario.about,
                                                       "log": self.log}, indent=1) + "\n")


class Wine(Program):
    def start(self):
        from Xlib import display
        self.root = display.Display().screen().root
        game = pathlib.Path(os.environ["IJH_REF_GAME"])
        self.roots = [game]
        if not os.environ.get("IJH_REF_KEEP"):      # the six saved games of the disc and no state of an earlier level
            for folder in ("SAVE", "IJDATA"):
                shutil.rmtree(game / folder, ignore_errors=True)
            for source in (ROOT / ".local/game/SAVE").rglob("*"):
                if source.is_file():
                    target = game / "SAVE" / source.relative_to(ROOT / ".local/game/SAVE")
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(source, target)
        (game / RECORDING).write_bytes(self.scenario.recording())
        debug = os.environ.get("IJH_REF_TRACE")
        errors = open(self.out / "wine.log", "wb") if debug else subprocess.DEVNULL
        self.process = subprocess.Popen(["wine", "IJWIN.EXE", "-R", RECORDING], cwd=game, stdin=subprocess.DEVNULL,
                                        stdout=subprocess.DEVNULL, stderr=errors,
                                        env={**os.environ, "WINEDEBUG": debug or "-all"})
        end = time.monotonic() + 240     # Wine starts slowly on a busy computer
        while not self.pid:
            self.pid = self.find()
            if time.monotonic() > end:
                raise SystemExit("the program did not start")
            time.sleep(0.02)
        self.attach()

    @staticmethod
    def find():
        """The process that has the program mapped at its fixed address."""
        for entry in pathlib.Path("/proc").iterdir():
            if entry.name.isdigit():
                try:
                    if (entry / "cmdline").read_bytes().split(b"\0")[0].upper().endswith(b"IJWIN.EXE") and \
                            "\n00400000-" in "\n" + (entry / "maps").read_text():
                        return int(entry.name)
                except OSError:
                    pass
        return None

    def grab(self):
        from Xlib import X
        geometry = self.root.get_geometry()
        image = self.root.get_image(0, 0, geometry.width, geometry.height, X.ZPixmap, 0xFFFFFFFF)
        return numpy.frombuffer(image.data, numpy.uint8).reshape(geometry.height, geometry.width, 4)[:, :, 2::-1]

    def shot(self, name):
        time.sleep(0.1)                         # Wine hands pictures to the screen in another thread, which still runs
        self.pictures[name] = self.grab()       # compressing takes longer than a step

    def stop(self):
        if self.memory:
            os.close(self.memory)
        # Wine's server stays for the next scenario, because it starts slowly.
        self.kill()


class Ours(Program):
    mode = "--classic"

    def start(self):
        work = self.out / "home"
        saves = work / "data/saves"
        saves.mkdir(parents=True)
        self.roots = [saves]
        (work / RECORDING).write_bytes(self.scenario.recording())
        self.fifo = work / "script"
        os.mkfifo(self.fifo)
        program = os.environ.get("IJH_NATIVE") or ROOT / "build/Reference/src/reference/ijh-reference"
        with open(self.out / "ours.log", "wb") as log:
            self.process = subprocess.Popen(
                [program, "--config-dir", work / "config", "--data-dir", work / "data", "--game-dir", ROOT / ".local/game",
                 "--headless", self.mode, "--log-level", "debug", "--script", self.fifo, "--output", self.out,
                 "--replay", work / RECORDING], stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                env={**os.environ, "SDL_AUDIODRIVER": "dummy", "SDL_VIDEODRIVER": "dummy", "IJH_PORT": os.environ.get("IJH_PORT", "original")})
        self.pid = self.process.pid
        # Open for both directions, so that it does not wait for a program that has already given up.
        self.commands = open(os.open(self.fifo, os.O_RDWR), "w", buffering=1)
        self.attach()

    def shot(self, name):
        """The "shot" command of the program's test scripts; its thread runs while the game stands still."""
        file = self.out / f"{name}.png"
        self.commands.write(f"shot {name}.png\n")
        end = time.monotonic() + 5
        while time.monotonic() < end and not file.exists():     # it exists as soon as the picture was taken
            time.sleep(0.0005)

    def stop(self):
        os.close(self.memory)
        time.sleep(0.3)     # for the last picture
        self.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("side", choices=["wine", "ours"])
    parser.add_argument("scenarios", nargs="+")
    parser.add_argument("--enhanced", action="store_true", help="ours with the Enhanced profile, in the folder enhanced")
    parser.add_argument("--out", help="name of the output folder instead of wine or ours")
    parser.add_argument("--timeout", type=float, default=240)
    options = parser.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    status = 0
    if options.enhanced:
        Ours.mode, options.out = "--enhanced", options.out or "enhanced"
    for name in options.scenarios:
        scenario = Scenario(name)
        program = (Wine if options.side == "wine" else Ours)(
            scenario, BASE / "captures" / name / (options.out or options.side))
        program.start()
        try:
            if not program.run(options.timeout):
                status = 1
                if options.side == "wine":
                    Image.fromarray(program.grab()).save(program.out / "failed.png")
        finally:
            program.stop()
            program.finish()
    return status


if __name__ == "__main__":
    sys.exit(main())
