# Program versions

ijh-native runs exactly one program: `IJWIN.EXE` of the 1998 CD, byte for byte. It is a 32-bit PE file of 337,920 bytes with image base `0x400000`, linked on 1998-08-06.

| SHA-256 | Origin | What happens |
| --- | --- | --- |
| `6dd5cd80559771e7f11890f07e9cbebeb76b972bddbaa3f9f05ecfdd80df506f` | original CD | runs |
| `91bc01958d039f0bdbe5cdad9075628a0d87656f308ed9ec121cf0a88967a024` | rip of 2005 | the import restores the original |
| `3d2fc8199965b79d3e1663a9c42e3ecabdb5e70af5af7f31e24a8b81cd70d47b` | separate "fix" | the same, when it lies in a complete game folder |
| anything else | unknown | the import ends with "This version of the game is not supported" |

## Known changes

| Offset in the file | Address | Original | Changed | In | Effect |
| --- | --- | --- | --- | --- | --- |
| `0x1743E`, `0x1743F` | `0x41803E` | `75 14` | `90 90` | rip, fix | conditional jump of the CD check removed |
| `0x175F0`, `0x175F1` | `0x4181F0` | `75 3B` | `90 90` | rip, fix | conditional jump of the CD check removed |
| `0x01F86` | `0x402B86` | `57` | `C3` | fix | the function returns at once |
| `0x01FC3` | `0x402BC3` | `55` | `C3` | fix | the function returns at once |

At each of these offsets the import puts back the original byte if it finds the changed one, then computes the SHA-256. Only the original's digest is accepted, so a file with any further difference counts as unknown. The source is not modified, and a changed program is never written into an installation or run. `manifest.json` records the digest of the program as it was found (`sources[].program_sha256`).

A changed program in a folder that is used in place is reported by validation and not started. Importing that folder makes a copy with the original program.

The table is in `src/installer/known.cpp`. A new version needs its own digest and file list there, and the runtime's addresses have to be checked against it.
