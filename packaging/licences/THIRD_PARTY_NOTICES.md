# Third-party notices

ijh-native is licensed under GPL-3.0 (see `LICENSE`). It contains no part of *Iron John Hawk: The Shards of Power*.

## Compiled into the programs

| Component | Licence |
|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | MIT, © Niels Lohmann. Parts: © Björn Hoehrmann (MIT), © Florian Loitsch (MIT), © The Abseil Authors (Apache-2.0), © Evan Nemerson (CC0-1.0) |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT, © Advanced Micro Devices, Inc. |

Full notices: `compiled-in`.

## Shared libraries

| Component | Licence |
|---|---|
| [FFmpeg](https://ffmpeg.org/) (libavformat, libavcodec, libavutil) | LGPL-2.1-or-later. This software uses unmodified libraries from the FFmpeg project under the LGPLv2.1 |
| [Qt 6](https://www.qt.io/) (Widgets, Svg, Concurrent) | LGPL-3.0; third-party parts are listed in `usr/share/licenses/qt/THIRD-PARTY.txt` |
| [GLib](https://gitlab.gnome.org/GNOME/glib) (needed by Qt) | LGPL-2.1-or-later |
| [SDL 3](https://www.libsdl.org/) | zlib |
| [libarchive](https://www.libarchive.org/) | BSD-2-Clause |
| [OpenSSL](https://www.openssl.org/) | Apache-2.0 |
| [zlib](https://zlib.net/) | zlib |
| [libpng](http://www.libpng.org/) | libpng-2.0 |

The AppImage also contains libraries that these need. Each one is listed with version and licence in
`usr/share/doc/ijh-native/bundled-libraries.json`; the texts are in `usr/share/licenses`. `SOURCES.md` in the same
directory names the source code of the LGPL components and contains the offer to provide it.

FFmpeg is built without its GPL and non-free parts, with only the AVI demuxer and the decoders for Indeo 5, uncompressed
video and 16-bit PCM. `usr/share/licenses/ffmpeg/configuration.txt` has the exact configure options, and
`packaging/container/build-libraries.sh` in the source code repeats the build.

## Separate program in the AppImage

| Component | Licence |
|---|---|
| [AppImage runtime](https://github.com/AppImage/type2-runtime) 20251108 | MIT; contains libfuse (LGPL-2.1), squashfuse (BSD-2-Clause), musl (MIT), zstd (BSD-3-Clause), zlib, mimalloc (MIT) |

## Duties when an image is passed on

- Publish `<image name>-sources.tar` in the same place (`packaging/collect_sources.py` makes and checks it).
- Keep the licence texts, `SOURCES.md` and this file in the image; the content gate refuses an image without them.
- LGPL libraries stay separate files that a user may replace.
- Patents are not covered by these licences. Nobody has checked Indeo 5 for this project.
