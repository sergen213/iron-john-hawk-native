# Cache of enlarged images

Folder: `$XDG_CACHE_HOME/ijh-native/enhanced`. It holds images made from the user's own copy of the game. Never pass it on. It can be
deleted at any time; missing images are made again.

## Commands

```sh
ijh-native --generate-enhancements        # everything that is missing
ijh-native --rebuild-enhancement-cache    # from the beginning
ijh-native --clear-enhancement-cache
```

`--threads N` limits the processor use. Algorithms, factor and edges come from the settings. Output:
`progress <done> <total> <text>`. Ctrl+C or SIGTERM stops after the images in work; the next run goes on from there. Exit status: 0 done, 1 error,
2 wrong arguments, 130 stopped.

## Files

`<first two digits>/<key>-<kind>-<algorithm>-<factor>x-<soft|hard>-<key version>.<algorithm version>.enh`

- **Key**: 64-bit hash of the image data in the program's memory, with size, coding and palette. For scenery: the mask, the numbers of the
  tiles below it and the level. `src/enhance/key.h` is used by the running game and by the preparation, so both find the same files.
- **Versions**: raise `kAlgorithmVersion` (`enlarge.h`) when a result changes and `kKeyVersion` when a key changes. Old files are then
  ignored; clearing removes them.
- **Contents**: a header with checksum, then the colour planes as differences from their neighbours, packed with as many bits as each
  block of 16 needs.
- Files are written under a temporary name and renamed. Several processes can use the folder at once.
- A file with a wrong length, name or checksum counts as missing and is removed.
- `Cache::limit()` removes the files unused for longest. Nothing calls it by itself.

The format is made for speed. zlib (level 1) made the map tiles 21 % smaller at factor 4, but reading one took 61 ms, as long as enlarging it.

| Factor 4, CPU time on a busy machine | Enlarge (`sharp`) | Read from the cache |
|---|---|---|
| Map tile, 640x400 | 66 ms | 22 ms |
| Scenery, average | 19 ms | 4.4 ms |
| Figure, average | 5.3 ms | 0.8 ms |

## The whole game

22680 images: 411 tiles, 1189 scenery cut-outs, 11421 figures, 9659 shadows. All `sharp`, 16 threads:

| Factor | Disk space | CPU time | Elapsed |
|---|---|---|---|
| 2 | 1.4 GB | 4.2 min | 66 s |
| 3 | 2.6 GB | 6.4 min | 63 s |
| 4 | 4.0 GB | 3.3 min | 74 s |

Other programs used the machine heavily (load 55 to 78), so the times vary by a factor of two and do not compare the factors with
each other. An idle machine was not available. A run with nothing to do takes about a second.

## In the game

`Service` (`src/enhance/service.h`) enlarges what the game shows on up to six threads with low priority. A request never waits for work or
the disk; until the result is there the caller shows the original. It answers from memory (256 MB), then from the cache, else it enlarges and
writes the file when nothing else is waiting. Images are ordered by priority, and asking twice makes one job.

## Checked

`tests/enhance`: damage in every part of a file, four processes writing the same files, stopping and going on, requests that are repeated,
reordered and cancelled. With the real game: 1349 pictures and masks drawn in 22 level runs all had a key that the preparation had computed;
stopping with SIGTERM left 990 whole files and the next run made the other 21690; two complete runs gave identical files.
