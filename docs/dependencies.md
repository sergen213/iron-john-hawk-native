# Dependencies

Read on 2026-12-23 from the import table of the original program and from the `CMakeLists.txt` files of this tree; source paths corrected on
2026-12-26. Check this list again before a release.

## What the original needs

`IJWIN.EXE` (sha256 `6dd5cd80…506f`), imported functions. `ijh-native` has none of these libraries and no imitation of them; its game code asks `src/host`
for what it needs. Only `ijh-reference`, which runs the original for comparisons, answers the imports themselves, in `src/reference/win32`.

| Windows library | Functions | In `ijh-native` | In `ijh-reference` |
|---|---|---|---|
| KERNEL32 | 97 | `src/host/files.cpp`, `settings.cpp`, and the C++ library | `kernel32.cpp`, `files.cpp`, `locale.cpp` |
| mss32 (Miles Sound System) | 41, among them `AIL_redbook_*` for CD music | `src/host/sound.cpp`, `music.cpp`, `clock.cpp` with `src/audio` | `miles.cpp` |
| USER32 | 25 | `src/app` (window and events) | `user32.cpp` |
| smackw32 (Smacker) | 9 | `src/host/film.cpp` with `src/video` | `smack.cpp` |
| ole32 | 3 | `src/host/picture.cpp`. DirectDraw has no import and is created through COM | `misc.cpp`, `ddraw.cpp` |
| DINPUT | 1 | `src/host/input.cpp` | `dinput.cpp` |

`mss32.dll` and `smackw32.dll` lie on the user's disc. They are neither loaded nor shipped. No GDI32, WINMM or DDRAW import exists.

## What the programs link

| Library | Used by | Why | Version required | Checked with | Licence |
|---|---|---|---|---|---|
| [SDL 3](https://github.com/libsdl-org/SDL) | `src/app`, `src/audio`, `src/renderer`, `src/launcher` | Window, input, sound output, list of sound devices in the launcher | 3.2.0 (`scripts/install-deps.sh`) | 3.4.22 | Zlib |
| [FFmpeg](https://ffmpeg.org/legal.html): libavformat, libavcodec, libavutil | `src/video` | Smacker films (decoders `smackvid`, `smackaud`) | – | libavcodec 63.24 | LGPL-2.1-or-later; distributions often ship a GPL build |
| Vulkan headers | `src/renderer` | Vulkan back end | – | 1.4.370 | Apache-2.0 or MIT |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | `src/renderer` | GPU memory; compiled in | – | 3.5.0 | MIT |
| [nlohmann/json](https://github.com/nlohmann/json) | `src/app`, `src/installer` | Reports, import manifest; compiled in | 3.9 | 3.12.0 | MIT |
| [OpenSSL](https://github.com/openssl/openssl), Crypto only | `src/installer` | SHA-256 | – | 4.1.1 | Apache-2.0 |
| [libarchive](https://github.com/libarchive/libarchive) | `src/installer` | ZIP, 7z, RAR and disc images | – | 3.8.11 | BSD-2-Clause, some files under other BSD terms |
| [zlib](https://zlib.net/) | `src/formats` | PNG files | – | 1.4 | Zlib |
| [Qt 6](https://doc.qt.io/qt-6/licensing.html): Widgets, Svg, Concurrent | `src/launcher` only | Launcher window, icons, background work | 6.5 | 6.12.1 | LGPL-3.0 or GPL |
| POSIX threads | `src/core` | Threads | – | system | part of glibc, LGPL-2.1-or-later |

The Vulkan loader, OpenGL and the graphics driver come from the system and are opened at run time.

All of these licences allow use in a GPL-3.0 program. Apache-2.0 is compatible with version 3 of the GPL, not with version 2.

## Build and test only

CMake 3.30, Ninja, a C++26 compiler (GCC 16.2 on the development machine), pkg-config, a GLSL compiler (`glslc` or `glslangValidator`), Qt's
translation tools and Python 3. Tests: [GoogleTest](https://github.com/google/googletest) (BSD-3-Clause) and Qt Test. The test tool
`tools/fake-input` needs the Wayland client library (MIT) and is skipped without it.

"Checked with" is the version on the development machine, not the lowest one that works. `scripts/install-deps.sh --check` reports what is
missing.

Packages contain small builds of FFmpeg and libarchive of our own ([packaging.md](packaging.md#ffmpeg-and-libarchive)).

## Code taken over

xBRZ (GPL-3.0), FSR 1 (MIT) and rardecode (BSD-2-Clause): see [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md#code-taken-over).

## Considered, not used

| | Reason |
|---|---|
| Wine, Proton | No Wine at run time is the goal of the project |
| libsmacker | FFmpeg already decodes Smacker |
| libcdio | The importer reads images itself and asks the Linux kernel for real drives |
| unshield | The game files lie uncompressed on the disc |
| slang-shaders | Allowed, but not in the tree; see [external-research.md](external-research.md) |
| cnc-ddraw, DDrawCompat, dxwrapper, DxWnd | Windows programs |
