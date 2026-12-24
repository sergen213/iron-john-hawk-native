# What can be modernized

Judged by what the disc contains and what the program does. "Done" means that it exists; whether it was checked is in the [compatibility matrix](compatibility-matrix.md).

| Wish | Possible | Basis or obstacle | State |
|---|---|---|---|
| Larger window without blur | yes | exact scaling | done |
| Enlarged map, figures, display | yes | all are separate images | done |
| New details in the pictures | no | they would be invented | not planned |
| Soft contours | yes | masks can be redrawn at a higher resolution | done |
| More of the map at the sides | yes | maps are larger than the view | done, up to 32:9 |
| Smooth movement at high rates | yes | positions of two steps are known | done; 69 ms delay |
| Smooth animation | no | 14.4 drawings a second, large differences between them. Interpolated drawings smear | not planned |
| Faster simulation | no | all rules count steps | not planned |
| Light on the ground from shots and fire | yes, flat | position, colour and range are known; depth is not | done |
| Real light and shadow, ray tracing | no | the map is one painting without depth or normals | not planned |
| Light that stops at walls | in part | areas give walls and heights, but not their pictures | open |
| Soft shadows, contact shadows | yes | shadows are separate masks | done |
| Shadows that follow a light | no | one drawn shape per frame | not planned |
| Depth of field, fog by depth | no | no depth | not planned |
| Parallax | no | one layer | not planned |
| HDR | no gain | 5 or 6 bits per channel ([decision 7](architecture-decisions.md#7-no-hdr-output)) | not planned |
| Controllers, own keys | yes | translated into the original's keys | done |
| Walking at any speed or angle | no | scripts know yes or no and 16 directions | not planned |
| Automatic saves, backups | yes | the program's own routines can be called | see [checkpoint-system.md](checkpoint-system.md) |
| Enlarged films | whole picture only | 600x300, 256 colours | done like menus |
| Stereo position of sounds | yes, but new | the original has loudness only | open; would need a switch |
| Other languages | texts only | texts are in scripts and in pictures, speech in films | not planned |
