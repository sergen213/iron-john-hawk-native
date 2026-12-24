# Third-party notices

ijh-native is licensed under GPL-3.0 (see [LICENSE](LICENSE)). It contains no part of *Iron John Hawk: The Shards of Power*.

## Source of this tree

The project was copied from Hooligans, a local project of the same owner under GPL-3.0. Hooligans was made from
[pizza2-native](https://github.com/sergen213/pizza2-native), commit `a1599af`, GPL-3.0, by the same owner.

## Compiled into the programs

| Component | Licence |
|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | MIT, © Niels Lohmann. Parts: © Björn Hoehrmann (MIT), © Florian Loitsch (MIT), © The Abseil Authors (Apache-2.0), © Evan Nemerson (CC0-1.0) |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT, © Advanced Micro Devices, Inc. |

The full texts are in `packaging/licences/compiled-in`.

## Code taken over

| Component | Commit or version | File here | Licence |
|---|---|---|---|
| [xBRZ](https://github.com/atheros/xbrzscale), rules and constants | 1.8, `a2d8dce` | `src/enhance/xbrz.cpp` | GPL-3.0, © Zenju |
| [AMD FidelityFX Super Resolution 1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR) (`ffx_fsr1.h`), written after it | v1.20210629 | `src/enhance/kernels.inc` | MIT, © 2021 Advanced Micro Devices, Inc. |
| [rardecode](https://github.com/nwaples/rardecode), ported from Go | see the file | `src/installer/rar.cpp`, `rar_ppm.h`, `rar_ppm.cpp` | BSD-2-Clause, © 2015 Nicholas Waples |

The notices are at the beginning of these files.

## Shared libraries

| Component | Licence |
|---|---|
| [SDL 3](https://www.libsdl.org/) | Zlib |
| [FFmpeg](https://ffmpeg.org/) (libavformat, libavcodec, libavutil) | LGPL-2.1-or-later. A build of a distribution can be GPL instead |
| [Qt 6](https://www.qt.io/) (Widgets, Svg, Concurrent) | LGPL-3.0 |
| [GLib](https://gitlab.gnome.org/GNOME/glib) (needed by Qt) | LGPL-2.1-or-later |
| [OpenSSL](https://www.openssl.org/) | Apache-2.0 |
| [libarchive](https://www.libarchive.org/) | BSD-2-Clause, some files under other BSD terms |
| [zlib](https://zlib.net/) | Zlib |

An AppImage also contains libraries that these need. The packaging scripts collect their licence texts and versions, and the
source code of the LGPL parts, into the image; `packaging/component-licences.json` lists them.

## Packaging

| Component | Licence |
|---|---|
| [AppImage runtime](https://github.com/AppImage/type2-runtime) | MIT; contains libfuse (LGPL-2.1), squashfuse (BSD-2-Clause), musl (MIT), zstd (BSD-3-Clause), zlib, mimalloc (MIT). Texts in `packaging/licences/appimage-runtime` |

## Knowledge, no code

- Facts about the disc come from [Redump](http://redump.org/disc/125677/).
- Facts about the "fix" for current Windows come from comparing its executable with the one on the disc. No code of it is used.
- Ideas from our other repositories are listed in [docs/reusable-components.md](docs/reusable-components.md).

The decoders for the Smacker films are part of FFmpeg. The libraries `mss32.dll` and `smackw32.dll` of the original game are not
included and not needed.

If code from another project is added, it is listed here first, with commit, file and licence.
