# Building

No game files are needed to build or to run the tests.

## Quick start

```sh
scripts/install-deps.sh          # shows what is missing, then installs it; --check only reports
scripts/build.sh                 # configure, build and test the linux-release preset
```

`scripts/build.sh --clang` uses Clang, `--preset linux-asan` and the other presets build diagnostic versions,
`--no-test` skips the tests. The same by hand:

```sh
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release --output-on-failure
```

| Preset | Use |
|---|---|
| `linux-release`, `linux-debug`, `linux-relwithdebinfo` | ordinary builds |
| `linux-asan`, `linux-ubsan` | sanitizers; undefined behaviour ends the program, so tests notice it |
| `linux-tsan` | thread sanitizer. Not tried with the running game |
| `linux-profile` | optimised, with frame pointers for `perf` |

CMake options: `IJH_BUILD_TESTS` (on), `IJH_BUILD_LAUNCHER` (on, needs Qt), `IJH_BUILD_INSPECTOR` (on, needs Qt), `IJH_BUILD_TOOLS` (on),
`IJH_BUILD_REFERENCE` (off), `IJH_WERROR` (off).

### The program for comparisons

`IJH_BUILD_REFERENCE=ON` also builds `ijh-reference` and its tests. It maps the `IJWIN.EXE` of your copy and runs it, to compare our functions with it
([testing.md](testing.md#comparison-with-the-original)). Only developers need it; it is not installed and never shipped.

```sh
cmake --preset linux-release -DIJH_BUILD_REFERENCE=ON
cmake --build --preset linux-release          # build/linux-release/src/reference/ijh-reference
```

## Requirements

Linux on x86-64, CMake 3.30, Ninja, and a compiler with C++26 mode: GCC 14 or newer, or Clang. Libraries and licences:
[dependencies.md](dependencies.md).

| System | Notes |
|---|---|
| Arch, CachyOS | Everything is packaged |
| Ubuntu 24.04 | Qt 6.4 is too old for the launcher (6.5): build with `scripts/build.sh -- -DIJH_BUILD_LAUNCHER=OFF`, or everything with `packaging/build-in-container.sh`. g++-14 is a separate package. CMake is too old and SDL3 is missing: the script installs CMake 4.4.6 and builds SDL 3.4.18 in `build/deps` |
| Debian 13 | Everything is packaged |
| Fedora | Everything is packaged |

The films need FFmpeg's `smackvid` and `smackaud` decoders and its `smk` demuxer. `ffmpeg -decoders | grep smack` shows whether a
system has them. Without them the program builds and the films are missing.

Downloads are pinned and checked by SHA-256. `scripts/build.sh` finds `build/deps` by itself; for plain CMake add
`-DCMAKE_PREFIX_PATH=$PWD/build/deps`. An ordinary build uses no network.

**What was tested:** the dependency script against stand-ins for the package managers of all three families
(`packaging/tests/test_scripts.py`). It has not installed anything on Ubuntu, Debian or Fedora.

## Install

```sh
cmake --install build/linux-release --prefix ~/.local
```

installs the programs, the menu entry, the icon and the licences. For a file to pass on, see [packaging.md](packaging.md).
