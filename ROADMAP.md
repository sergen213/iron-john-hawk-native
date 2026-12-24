# Roadmap

**Built** means that the part exists. What was checked is in [TEST_RESULTS.md](TEST_RESULTS.md).

| Milestone | State | Open |
|---|---|---|
| M0 Discovery | done | |
| M1 Original installation | done | |
| M2 Import | done | a real CD drive |
| M3 Native platform | done | |
| M4 File formats | done | meaning of a few fields ([list](docs/resource-formats.md#open)) |
| M5 Graphics | done | AMD and Intel graphics |
| M6 Backgrounds and animation | done | |
| M7 Movement and collision | built | results of the comparison with the original |
| M8 Combat and enemies | built | play all weapons and enemies |
| M9 Sound and films | built | listen to it next to the original |
| M10 Progress and saves | built | saves from an original Windows installation |
| M11 Whole campaign | **open** | play all 22 levels, end and credits |
| M12 High refresh rates | built | real monitors from 60 to 240 Hz |
| M13 Enlarged pictures | built | |
| M14 Wide picture | built | play it through, above all the scenes |
| M15 Light and shadows | built | |
| M16 Controllers and automatic saves | built | real controllers |
| M17 Inspector | built | |
| M18 Performance and Steam Deck | in part | measurement on an idle machine; a real Deck |
| Release | **open** | licence texts in the packages, protected release environment, everything above |

## Before the first release

1. Play the campaign once in Classic and once in Enhanced, and fill in the table in [docs/level-compatibility.md](docs/level-compatibility.md).
2. Remove or fix the entries under "Ours" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md) that are no decision.
3. Test the AppImage on a second computer with other graphics.
4. Measure on an idle machine and fill in [PERFORMANCE.md](PERFORMANCE.md).

## Perhaps later

- Light that stops at walls, worked out from the areas of a level
- Position of sounds in stereo, as an option
- A size limit for the cache of enlarged pictures

Not planned, with reasons: [docs/modernization-feasibility.md](docs/modernization-feasibility.md).
