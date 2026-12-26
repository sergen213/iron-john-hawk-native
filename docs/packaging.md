# Packaging

```sh
packaging/build-in-container.sh          # everything to hand out: both AppImages and SHA256SUMS in dist/
```

| Script in `packaging/` | Purpose |
|---|---|
| `build-appimage.sh` | AppImages from this machine's libraries |
| `build-in-container.sh` | the same inside Ubuntu 24.04: **the images to hand out** |
| `smoke-test.sh` | starts an image in a clean Ubuntu 24.04; with `--media` also import, verification and the game |
| `content_gate.py` | refuses game files and anything unexpected |
| `bundle_runtime.py` | copies libraries, Qt plugins and their licence texts |
| `check_repository.py` | refuses game files, images and decompiler output among tracked and new files |
| `collect_sources.py` | packs and checks the source code of the bundled LGPL components |

Results in `dist/`:

- `iron-john-hawk-native-linux-x86_64-<version>.AppImage`: game host and launcher
- `ijh-inspector-linux-x86_64-<version>.AppImage`: development tool for looking into game files. It is made as soon as
  `src/inspector` exists; until then the build says that it was skipped
- `SHA256SUMS` for the images of the last run: `cd dist && sha256sum --check SHA256SUMS`

`<version>` is the CMake version on a release tag, otherwise `<version>-dev.<commit>`, with `-dirty` for uncommitted changes.
There is no separate portable archive: `--appimage-extract` turns an image into an ordinary directory that starts with
`squashfs-root/AppRun`. `--no-launcher` makes a small trial image with the game host only.

## Contents

- the programs, menu entry, AppStream data, icon
- FFmpeg and libarchive in small builds of our own, OpenSSL's libcrypto, zlib, SDL3, Qt 6 with the Wayland, xcb and
  offscreen platforms, and what these need
- licence texts in `usr/share/licenses`; library versions in `usr/share/doc/ijh-native/bundled-libraries.json`

No extraction program is included or looked for: the importer reads disc images itself and archives with libarchive and its own
RAR code. Taken from the host: C and C++ runtime, GPU drivers and loaders, X11 and Wayland client libraries, audio, D-Bus,
fontconfig and freetype.

Without arguments, or with `--launcher`, the main image starts the launcher. Any other first argument goes with all others
to `ijh-native`. The inspector image passes everything to `ijh-inspector`. No library path is exported to child programs.

### FFmpeg and libarchive

`container/build-libraries.sh` builds both from pinned sources. FFmpeg has only the demuxers `smacker` and `wav`, the decoders
`smackvid` (called `smacker` by configure), `smackaud` and `pcm_s16le`, and the protocol `file`: three libraries, LGPL-2.1-or-later. Distributions link theirs
with dozens of further libraries, some of them GPL. libarchive has no libxml2, ACL or encryption support; archives with a
password cannot be imported.

## Which image for whom

| Build | glibc | CPU | Use |
|---|---|---|---|
| Container | 2.38; the build fails above 2.39 | x86-64 | distribution |
| Directly on a rolling distribution | that of the system | that of its packages | this computer |

`build-in-container.sh` uses podman, docker or bubblewrap, in this order. The bubblewrap path needs no daemon and no
root: it unpacks Ubuntu's base image below `build/container` and runs the same `container/setup-noble.sh`. The first run
downloads about 1 GB and takes several minutes; so does the first run after a change in `packaging/container`.

## Content gate

It runs on the directory and again on the finished image, and stops the build when a file

- is identical to an original file (SHA-256). `original-files.sha256` holds hashes only, so CI needs no game. It covers the disc
  image and its files, the music tracks, the installed copy, the members of all GOB archives and the archives they came in,
- is not on the list of expected paths, or its content does not match its type (x86-64 ELF, text, project icon),
- has a game or media extension (`.gob`, `.gav`, `.smk`, `.lvl`, `.sav`, `.iso`, `.exe`, `.dll`, `.wav`, ...), is larger than
  48 MiB, or takes the total above 320 MiB,
- contains a 32-bit Windows program, a Smacker or AVI film, a sound file, a GOB archive, a GAV sprite, an InstallShield cabinet
  or disc sectors, whatever its name,
- is one of our own files and, when original media are below `.local`, contains a sample from any of them.

Limits: levels, saved games and fonts have no signature, so altered ones are found only by extension or sample. Original data
that was altered, for example compressed, *and* compiled into a program would not be recognised. Refresh the hashes with
`packaging/content_gate.py --write-hashes PATH...`.

## Clean environment test

```sh
packaging/smoke-test.sh IMAGE.AppImage
packaging/smoke-test.sh --media 'Disc.cue' --media Game.rar --media Game.7z IMAGE.AppImage
```

Both unpack a fresh Ubuntu 24.04 without Wine and extraction tools, and check the libraries, `--version`, `--self-test`, and that
the launcher or inspector stays open. The second command imports each medium into its own home directory with spaces in its name
and verifies the installation. With the first medium it also starts the game without a display and then starts everything again
without a new import. Pictures and logs are in `build/smoke-test`; look at them, the test only checks that they are not empty.
No window, GPU or sound device takes part.

## Releases

`.github/workflows/appimage.yml` builds test images for every push to `main`. `release.yml` starts only by hand, from a
tag, with a typed confirmation, and waits for approval of the `release` environment. **That environment must be created
with required reviewers in the repository settings first; without them GitHub does not ask.** It creates a draft.

The release job needs a passed CI run, both images, a passed content gate, release notes in `docs/release-notes/<tag>.md`
without a `DRAFT` line, and a complete source archive for each image. It stops when one of them is missing.

## Licences and source code

`bundle_runtime.py` puts into the image:

- the notice of each library, and every text in Debian's `common-licenses` that a notice refers to
- notices for code compiled into our programs (`licences/compiled-in`) and for third-party code inside Qt and SDL
- FFmpeg's configure options in `licenses/ffmpeg/configuration.txt`
- `bundled-libraries.json` with name, version, licence and origin of each library. The licence of an Ubuntu library comes
  from `component-licences.json`; a library that is not in it stops the build
- `SOURCES.md`: exact source packages of the LGPL components, a written offer, and how to replace a library

```sh
packaging/collect_sources.py IMAGE.AppImage IMAGE-sources.tar
packaging/collect_sources.py --check IMAGE.AppImage IMAGE-sources.tar
```

The first command downloads those sources (Qt, FFmpeg, GLib, the AppImage runtime with libfuse) and checks their hashes.
Publish the archive beside the image. Images built directly on Arch or Fedora are refused here, because they are for local
use. Copyright licences do not cover patents; nobody has examined that question for the Smacker formats.

## Problems

| Symptom | Remedy |
|---|---|
| "Cannot mount AppImage" | Install fuse3, or set `APPIMAGE_EXTRACT_AND_RUN=1` |
| "version `GLIBC_…` not found" | The image was built directly on a newer system; use the container image |
| `modify_ldt` error, up to version 0.1.2 | The kernel or a sandbox blocks 32-bit code segments, which these versions need. Later ones do not |
