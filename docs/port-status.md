# State of the native port

The whole game is our own C++ source ([decision 0](architecture-decisions.md)). **`ijh-native` runs without `IJWIN.EXE`**: it has no PE loader, no 32-bit code
and no Win32 or DirectX layer, and opens no EXE or DLL. This is so since version 0.2.0; version 0.1.2 and older run the original program.
The original runs only in the development tool `ijh-reference`, next to our functions, to compare both.

<!-- counts: scripts/port-status.py -->
| | Functions | Bytes of original code | Share |
|---|---|---|---|
| In scope: the game itself | 514 and more | 199649 | 100.0 % |
| Rewritten | 345 | 151025 | 75.6 % |
| Proven equal | 317 | 145421 | 72.8 % |
| In use, but not compared: devices, messages, end after an error | 23 | 4499 | 2.3 % |
| Not needed any more: helpers of these | 142 | 27406 | 13.7 % |
| Never needed | 32 | 5459 | 2.7 % |
| Still original | 0 | 0 | 0.0 % |
| Between them: functions reached only through pointers, and tables | not counted yet | 16969 | 8.5 % |

The 309 functions of the C runtime are not rewritten; our own libraries take their place.

| Address | Function | Source | Comparisons | Different |
|---|---|---|---|---|
| `0x40120c` | draw a picture of a film | `src/port/screens_drawing.cpp` | 35516 | 0 |
| `0x401b64` | draw the map in front of an object | `src/port/drawing.cpp` | 600877 | 0 |
| `0x40313c` | end after an error | `src/port/screens_start.cpp` | only used | - |
| `0x403240` | end all parts of the program | `src/port/screens_trial.cpp` | 3 | 0 |
| `0x403294` | start all parts of the program | `src/port/screens_trial.cpp` | only used | - |
| `0x403530` | load the fonts | `src/port/screens_start.cpp` | 10 | 0 |
| `0x4035d0` | free all fonts | `src/port/screens_trial.cpp` | 3 | 0 |
| `0x403738` | end the recordings | `src/port/screens_start.cpp` | 0 | 0 |
| `0x4037a8` | steps of a level until its end | `src/port/screens_start.cpp` | 14031 | 0 |
| `0x403800` | play a level | `src/port/screens_trial.cpp` | 2 | 0 |
| `0x40384c` | play a saved game | `src/port/screens_trial.cpp` | 1 | 0 |
| `0x403898` | program with its options | `src/port/screens_start.cpp` | 3 | 0 |
| `0x403ef0` | run the program | `src/port/screens_start.cpp` | only used | - |
| `0x403f80` | unmark pictures | `src/port/resources_pictures.cpp` | 22740 | 0 |
| `0x403fe0` | start the picture cache | `src/port/resources_pictures.cpp` | 8 | 0 |
| `0x4040c8` | end the picture cache | `src/port/resources_pictures.cpp` | 169 | 0 |
| `0x4040dc` | add a picture file | `src/port/resources_pictures.cpp` | 806 | 0 |
| `0x404110` | add a picture by its name | `src/port/resources_pictures.cpp` | 806 | 0 |
| `0x404154` | add a picture | `src/port/resources_pictures.cpp` | 806 | 0 |
| `0x404378` | remove a picture | `src/port/resources_pictures.cpp` | 382 | 0 |
| `0x404450` | free pictures | `src/port/resources_pictures.cpp` | 136 | 0 |
| `0x4044f0` | get a picture | `src/port/resources_pictures.cpp` | 221318 | 0 |
| `0x4046e4` | release a picture | `src/port/resources_pictures.cpp` | 220818 | 0 |
| `0x4047a0` | read the settings | `src/port/screens_start.cpp` | 10 | 0 |
| `0x404d20` | open a level's text | `src/port/levels_reader.cpp` | 1232 | 0 |
| `0x404f20` | close a level's text | `src/port/levels_reader.cpp` | 1226 | 0 |
| `0x404f5c` | use a list of keywords | `src/port/resources_level.cpp` | 5476 | 0 |
| `0x404f88` | next keyword | `src/port/resources_level.cpp` | 13240 | 0 |
| `0x4051a0` | read a number | `src/port/resources_level.cpp` | 13902 | 0 |
| `0x405254` | read a number if there is one | `src/port/resources_level.cpp` | 2594 | 0 |
| `0x405400` | read a truth value | `src/port/resources_level.cpp` | 1278 | 0 |
| `0x4054b4` | read a text | `src/port/resources_level.cpp` | 4669 | 0 |
| `0x4057e8` | start the files of scripts | `src/port/media_start.cpp` | 1419 | 0 |
| `0x40581c` | nothing | `src/port/messages.cpp` | only used | - |
| `0x405888` | open a store for a script | `src/port/screens_files.cpp` | 11 | 0 |
| `0x4058f0` | close what a script has open | `src/port/screens_files.cpp` | 4 | 0 |
| `0x40593c` | write for a script | `src/port/screens_files.cpp` | 33 | 0 |
| `0x405964` | read for a script | `src/port/screens_files.cpp` | 33 | 0 |
| `0x405990` | start copies of archives | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x405a84` | end copies of archives | `src/port/resources_disc.cpp` | 8 | 0 |
| `0x405b48` | current drive | `src/port/resources_disc.cpp` | 360 | 0 |
| `0x405be4` | size of a file | `src/port/resources_disc.cpp` | 464 | 0 |
| `0x405c20` | can a file be read | `src/port/resources_disc.cpp` | 208 | 0 |
| `0x405c4c` | free space of a drive | `src/port/resources_disc.cpp` | 264 | 0 |
| `0x405dec` | copy an archive | `src/port/resources_disc.cpp` | 48 | 0 |
| `0x405eb0` | from the last character | `src/port/resources_disc.cpp` | 216 | 0 |
| `0x405ef8` | make a list of copies | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x405f2c` | read the list of copies | `src/port/resources_disc.cpp` | 18 | 0 |
| `0x406008` | write the list of copies | `src/port/resources_disc.cpp` | 248 | 0 |
| `0x406070` | size of all copies | `src/port/resources_disc.cpp` | 296 | 0 |
| `0x4060b8` | drop a copy from the list | `src/port/resources_disc.cpp` | 48 | 0 |
| `0x40612c` | make room for an archive | `src/port/resources_disc.cpp` | 96 | 0 |
| `0x406220` | add a copy to the list | `src/port/resources_disc.cpp` | 48 | 0 |
| `0x4063b4` | use the copy of an archive | `src/port/resources_disc.cpp` | 10329 | 0 |
| `0x4065bc` | use the copy of a level | `src/port/resources_disc.cpp` | 208 | 0 |
| `0x4068b0` | ask for the disc | `src/port/messages.cpp` | only used | - |
| `0x4068f4` | start the messages | `src/port/messages.cpp` | only used | - |
| `0x40697c` | message | `src/port/messages.cpp` | only used | - |
| `0x406a7c` | end after an error | `src/port/messages.cpp` | only used | - |
| `0x4072ec` | is it a folder | `src/port/levels_folders.cpp` | 706 | 0 |
| `0x40733c` | make folders | `src/port/levels_folders.cpp` | 247 | 0 |
| `0x4073d4` | remove a folder | `src/port/levels_folders.cpp` | 156 | 0 |
| `0x4074a0` | copy files | `src/port/levels_folders.cpp` | 344 | 0 |
| `0x407688` | remove files | `src/port/levels_folders.cpp` | 292 | 0 |
| `0x407848` | first free name | `src/port/levels_folders.cpp` | 72 | 0 |
| `0x4078ec` | forget all archives | `src/port/resources_archive.cpp` | 10 | 0 |
| `0x407918` | report open archives | `src/port/resources_archive.cpp` | 8 | 0 |
| `0x40795c` | close all archives | `src/port/resources_archive.cpp` | 104 | 0 |
| `0x4079e4` | open an archive | `src/port/resources_archive.cpp` | 10492 | 0 |
| `0x407c1c` | close an archive | `src/port/resources_archive.cpp` | 10495 | 0 |
| `0x407c5c` | read an archive's header | `src/port/resources_archive.cpp` | 9812 | 0 |
| `0x407dd0` | read an archive's index | `src/port/resources_archive.cpp` | 47 | 0 |
| `0x407eb4` | index of an archive | `src/port/resources_archive.cpp` | 8798 | 0 |
| `0x407fdc` | find in an archive | `src/port/resources_archive.cpp` | 9885 | 0 |
| `0x408474` | record in an archive | `src/port/resources_archive.cpp` | 24 | 0 |
| `0x4084b8` | read a file of an archive | `src/port/resources_archive.cpp` | 10730 | 0 |
| `0x408660` | dialog for a place to save | `src/port/screens_dialogs.cpp` | 1 | 0 |
| `0x408884` | choose a saved game | `src/port/screens_trial.cpp` | 4 | 0 |
| `0x408a30` | options | `src/port/screens_trial.cpp` | 2 | 0 |
| `0x408b28` | main menu of the program | `src/port/screens_trial.cpp` | 2 | 0 |
| `0x4090a0` | draw a dialog | `src/port/screens_trial.cpp` | 232623 | 0 |
| `0x40940c` | run a dialog | `src/port/screens_trial.cpp` | 17 | 0 |
| `0x409e40` | credits | `src/port/screens_trial.cpp` | 1 | 0 |
| `0x40a190` | write a setting | `src/port/media_start.cpp` | 1400 | 0 |
| `0x40a3a0` | keyboard thread | `src/port/media_keyboard.cpp` | only used | - |
| `0x40ac7c` | start the keyboard | `src/port/media_keyboard.cpp` | 2107 | 0 |
| `0x40ad50` | end the keyboard | `src/port/screens_trial.cpp` | 1400 | 0 |
| `0x40add4` | read the keyboard | `src/port/script_rehearsal.cpp` | 2564896 | 0 |
| `0x40b2d8` | record the keys | `src/port/screens_trial.cpp` | 1400 | 0 |
| `0x40b43c` | end the record of keys | `src/port/screens_trial.cpp` | 1960 | 0 |
| `0x40b4c0` | replay the keys | `src/port/screens_trial.cpp` | 3500 | 0 |
| `0x40b668` | end the replay of keys | `src/port/screens_trial.cpp` | 1155 | 0 |
| `0x40b698` | make a list of keys | `src/port/screens_trial.cpp` | 1406 | 0 |
| `0x40b6e4` | drop the list of keys | `src/port/screens_trial.cpp` | 1404 | 0 |
| `0x40b70c` | has somebody typed | `src/port/screens_trial.cpp` | 1234 | 0 |
| `0x40b71c` | typed key | `src/port/screens_trial.cpp` | 3516 | 0 |
| `0x40b770` | start the memory | `src/port/media_start.cpp` | 7 | 0 |
| `0x40b804` | allocate quietly | `src/port/resources_memory.cpp` | 22917 | 0 |
| `0x40b898` | allocate | `src/port/resources_memory.cpp` | 21363 | 0 |
| `0x40b8f8` | free | `src/port/resources_memory.cpp` | 24560 | 0 |
| `0x40bb34` | open the mouse | `src/port/screens_trial.cpp` | only used | - |
| `0x40bc5c` | close the mouse | `src/port/screens_trial.cpp` | only used | - |
| `0x40bcb8` | start the pointer | `src/port/screens_pointer.cpp` | only used | - |
| `0x40bd20` | end the use of the mouse | `src/port/screens_trial.cpp` | only used | - |
| `0x40bd8c` | read the mouse | `src/port/screens_trial.cpp` | 250309 | 0 |
| `0x40c290` | limit the pointer | `src/port/screens_trial.cpp` | 26 | 0 |
| `0x40c2ac` | record the movements | `src/port/screens_trial.cpp` | 0 | 0 |
| `0x40c444` | end the record of movements | `src/port/screens_trial.cpp` | 0 | 0 |
| `0x40c4c8` | replay the movements | `src/port/screens_trial.cpp` | 0 | 0 |
| `0x40c63c` | end the replay of movements | `src/port/screens_trial.cpp` | 0 | 0 |
| `0x40c694` | show the pointer from now on | `src/port/screens_pointer.cpp` | 20 | 0 |
| `0x40c6ec` | show no pointer any more | `src/port/screens_pointer.cpp` | 16 | 0 |
| `0x40c734` | update the pointer | `src/port/screens_trial.cpp` | 232562 | 0 |
| `0x40c754` | draw the pointer again | `src/port/screens_pointer.cpp` | 480704 | 0 |
| `0x40c800` | x of the pointer | `src/port/screens_pointer.cpp` | 2014 | 0 |
| `0x40c808` | y of the pointer | `src/port/screens_pointer.cpp` | 2014 | 0 |
| `0x40c810` | left button of the mouse | `src/port/screens_pointer.cpp` | 2014 | 0 |
| `0x40c820` | read the pointer now | `src/port/screens_trial.cpp` | 15514 | 0 |
| `0x40c85c` | hide the pointer | `src/port/screens_pointer.cpp` | 757 | 0 |
| `0x40c888` | clear the world | `src/port/levels_world.cpp` | 626 | 0 |
| `0x40c9a8` | free the world | `src/port/levels_world.cpp` | 117 | 0 |
| `0x40ca80` | free a type of objects | `src/port/resources_animations.cpp` | 2200 | 0 |
| `0x40dba4` | tell objects that they are restored | `src/port/levels_world.cpp` | 600 | 0 |
| `0x40dbf8` | object touches an area | `src/port/search.cpp` | 13392 | 0 |
| `0x40dea4` | area in front of a point | `src/port/drawing.cpp` | 81043 | 0 |
| `0x40e004` | draw what stands in front of an image | `src/port/drawing.cpp` | 243950 | 0 |
| `0x40e188` | point within an object | `src/port/search.cpp` | 112371 | 0 |
| `0x40e20c` | point inside an area | `src/port/collision.cpp` | 152271 | 0 |
| `0x40e37c` | object at a point | `src/port/search.cpp` | 55000 | 0 |
| `0x40e3e4` | target straight ahead | `src/port/search.cpp` | 15407 | 0 |
| `0x40e77c` | target in a cone | `src/port/search.cpp` | 15394 | 0 |
| `0x40ee88` | line of sight | `src/port/search.cpp` | 21132 | 0 |
| `0x40f1a8` | walk straight on | `src/port/search.cpp` | 22396 | 0 |
| `0x40fa94` | light palette | `src/port/light.cpp` | 80220 | 0 |
| `0x40fe78` | object on the screen | `src/port/drawing.cpp` | 83404 | 0 |
| `0x410130` | draw all objects | `src/port/drawing.cpp` | 1288 | 0 |
| `0x410e20` | objects draw the display | `src/port/script_step.cpp` | 878 | 0 |
| `0x410e58` | step of the game | `src/port/script_step.cpp` | 877 | 0 |
| `0x411264` | show an animation | `src/port/script.cpp` | 14336 | 0 |
| `0x4113a8` | set up an object | `src/port/levels_world.cpp` | 498 | 0 |
| `0x4116d8` | destroy an object | `src/port/script_step.cpp` | 70 | 0 |
| `0x411704` | load an animation | `src/port/resources_animations.cpp` | 1676 | 0 |
| `0x41261c` | new area | `src/port/areas.cpp` | 11022 | 0 |
| `0x412880` | copy an area | `src/port/areas.cpp` | 6600 | 0 |
| `0x41294c` | new copy of an area | `src/port/areas.cpp` | 3300 | 0 |
| `0x412990` | remove an area | `src/port/areas.cpp` | 3310 | 0 |
| `0x412a2c` | move an area | `src/port/script_places.cpp` | 1154 | 0 |
| `0x412a94` | turn an area | `src/port/areas.cpp` | 22000 | 0 |
| `0x412d24` | new lamp | `src/port/areas.cpp` | 3336 | 0 |
| `0x412d80` | new light area | `src/port/areas.cpp` | 11000 | 0 |
| `0x412ff8` | load areas | `src/port/levels_geometry.cpp` | 781 | 0 |
| `0x413478` | read a type of objects | `src/port/resources_types.cpp` | 782 | 0 |
| `0x4147cc` | skip a type of objects | `src/port/resources_types.cpp` | 104 | 0 |
| `0x41495c` | read an object | `src/port/levels_world.cpp` | 434 | 0 |
| `0x4149d8` | skip an object | `src/port/levels_world.cpp` | 1100 | 0 |
| `0x415520` | default rules | `src/port/levels_world.cpp` | 626 | 0 |
| `0x41554c` | contact with an area | `src/port/collision.cpp` | 88014 | 0 |
| `0x4163d8` | meet an area | `src/port/physics.cpp` | 6213 | 0 |
| `0x4164c0` | contact of two objects | `src/port/collision.cpp` | 25439 | 0 |
| `0x416ab0` | meet an object | `src/port/physics.cpp` | 1491 | 0 |
| `0x416cc4` | look for the next contact | `src/port/physics.cpp` | 6251 | 0 |
| `0x417014` | step of all objects | `src/port/physics.cpp` | 3410 | 0 |
| `0x417ad0` | start the music | `src/port/media_music.cpp` | 1407 | 0 |
| `0x417b74` | end the music | `src/port/screens_trial.cpp` | 2569 | 0 |
| `0x417ba8` | stop the music and forget it | `src/port/media_music.cpp` | 721 | 0 |
| `0x417bc0` | stop the music | `src/port/media_music.cpp` | 4010 | 0 |
| `0x417c04` | pause the music | `src/port/media_music.cpp` | 700 | 0 |
| `0x417c60` | resume the music | `src/port/media_music.cpp` | 3500 | 0 |
| `0x417c88` | volume of the music | `src/port/screens_trial.cpp` | 17688 | 0 |
| `0x417ea0` | choose a track | `src/port/media_music.cpp` | 4257 | 0 |
| `0x417f28` | report on the music | `src/port/media_music.cpp` | 350 | 0 |
| `0x417fd0` | start the disc | `src/port/media_music.cpp` | 1407 | 0 |
| `0x4180ac` | end the disc | `src/port/screens_trial.cpp` | 350 | 0 |
| `0x4180cc` | nothing read yet | `src/port/resources_open.cpp` | 24 | 0 |
| `0x4180e0` | bytes read so far | `src/port/resources_open.cpp` | 445 | 0 |
| `0x418248` | start of the folders | `src/port/resources_open.cpp` | 10 | 0 |
| `0x41833c` | is a file in an archive | `src/port/resources_open.cpp` | 10093 | 0 |
| `0x41841c` | find a file | `src/port/resources_open.cpp` | 11144 | 0 |
| `0x418750` | open | `src/port/screens_trial.cpp` | 11240 | 0 |
| `0x418b8c` | close a file | `src/port/screens_trial.cpp` | 11200 | 0 |
| `0x418c00` | go to | `src/port/screens_trial.cpp` | 16946 | 0 |
| `0x418c58` | place in a file | `src/port/screens_trial.cpp` | 2025 | 0 |
| `0x418c78` | read a file | `src/port/screens_trial.cpp` | 92238 | 0 |
| `0x418d08` | write a file | `src/port/screens_trial.cpp` | 152255 | 0 |
| `0x418d24` | get a character | `src/port/screens_trial.cpp` | 84610 | 0 |
| `0x418e48` | at the end | `src/port/screens_trial.cpp` | 10405 | 0 |
| `0x418ed4` | put a character back | `src/port/resources_open.cpp` | 11897 | 0 |
| `0x418f50` | start the stores | `src/port/media_stores.cpp` | 1755 | 0 |
| `0x418f88` | open the store | `src/port/screens_trial.cpp` | 14005 | 0 |
| `0x41909c` | close the store | `src/port/screens_trial.cpp` | 350 | 0 |
| `0x4190a4` | write to the store | `src/port/screens_trial.cpp` | 14000 | 0 |
| `0x419198` | read from the store | `src/port/screens_trial.cpp` | 14000 | 0 |
| `0x41926c` | delete a store | `src/port/media_stores.cpp` | 7000 | 0 |
| `0x4192d0` | keep between | `src/port/script.cpp` | 49004 | 0 |
| `0x419324` | clear the scripts | `src/port/levels_scripts.cpp` | 626 | 0 |
| `0x419408` | free the scripts | `src/port/levels_scripts.cpp` | 117 | 0 |
| `0x41b324` | load a module | `src/port/levels_scripts.cpp` | 3060 | 0 |
| `0x41b388` | load the global module | `src/port/levels_scripts.cpp` | 248 | 0 |
| `0x41b5cc` | find a path | `src/port/search.cpp` | 9080 | 0 |
| `0x41be1c` | value of a variable | `src/port/script.cpp` | 59692 | 0 |
| `0x41c850` | change a variable | `src/port/script.cpp` | 56950 | 0 |
| `0x41cb44` | point in a direction | `src/port/script_objects.cpp` | 731 | 0 |
| `0x41cbf4` | create an object | `src/port/script_objects.cpp` | 627 | 0 |
| `0x41cc8c` | create an area | `src/port/script_places.cpp` | 1459 | 0 |
| `0x41ce20` | draw lightning | `src/port/script_media.cpp` | 688 | 0 |
| `0x41d81c` | tell the objects around | `src/port/script_objects.cpp` | 1328 | 0 |
| `0x41d974` | create a light | `src/port/script_places.cpp` | 823 | 0 |
| `0x41da50` | create a light area | `src/port/script_places.cpp` | 552 | 0 |
| `0x41db64` | look for a path | `src/port/script_objects.cpp` | 1832 | 0 |
| `0x41dc80` | fill in a text | `src/port/script.cpp` | 7861 | 0 |
| `0x41de68` | angle | `src/port/script.cpp` | 47841 | 0 |
| `0x41df68` | direction | `src/port/script.cpp` | 48677 | 0 |
| `0x41e354` | run a procedure | `src/port/script.cpp` | 306983 | 0 |
| `0x426488` | run its own procedure | `src/port/script.cpp` | 27153 | 0 |
| `0x4264bc` | tell an object | `src/port/script.cpp` | 284223 | 0 |
| `0x426510` | update an object | `src/port/script_step.cpp` | 15905 | 0 |
| `0x4265f0` | start the list of sounds | `src/port/media_sound.cpp` | 3505 | 0 |
| `0x426678` | end the list of sounds | `src/port/media_sound.cpp` | 869 | 0 |
| `0x42668c` | add a sound | `src/port/media_sound.cpp` | 29184 | 0 |
| `0x4267b0` | add speech | `src/port/media_sound.cpp` | 10500 | 0 |
| `0x4268d4` | drop a sound | `src/port/media_sound.cpp` | 10666 | 0 |
| `0x426970` | a sound of the list | `src/port/media_sound.cpp` | 69665 | 0 |
| `0x426990` | nothing | `src/port/messages.cpp` | only used | - |
| `0x426994` | name of a sound | `src/port/media_sound.cpp` | 68215 | 0 |
| `0x4269c0` | start the sound | `src/port/media_sound.cpp` | 357 | 0 |
| `0x426ad0` | report on the sound | `src/port/media_sound.cpp` | 1400 | 0 |
| `0x426b9c` | end the sound | `src/port/screens_trial.cpp` | 350 | 0 |
| `0x426bbc` | try a volume | `src/port/screens_trial.cpp` | 29387 | 0 |
| `0x426c3c` | load the click | `src/port/screens_trial.cpp` | 4359 | 0 |
| `0x426dbc` | drop the click | `src/port/screens_trial.cpp` | 6841 | 0 |
| `0x426dfc` | play a sound | `src/port/media_sound.cpp` | 14069 | 0 |
| `0x4271c8` | repeat a sound | `src/port/media_sound.cpp` | 14062 | 0 |
| `0x427350` | repeats left | `src/port/media_sound.cpp` | 68915 | 0 |
| `0x42737c` | stop a sound | `src/port/media_sound.cpp` | 8830 | 0 |
| `0x4273c8` | state of a sound | `src/port/media_sound.cpp` | 69112 | 0 |
| `0x4273f8` | set the volume of a sound | `src/port/media_sound.cpp` | 4180 | 0 |
| `0x427464` | volume of a sound | `src/port/media_sound.cpp` | 704 | 0 |
| `0x427474` | pause the sounds | `src/port/media_sound.cpp` | 3609 | 0 |
| `0x4274cc` | resume the sounds | `src/port/media_sound.cpp` | 3512 | 0 |
| `0x427694` | tick of the clock | `src/port/media_start.cpp` | only used | - |
| `0x4276cc` | start the clock | `src/port/media_start.cpp` | 7 | 0 |
| `0x427738` | end the clock | `src/port/screens_trial.cpp` | 70 | 0 |
| `0x427760` | read the clock | `src/port/media_start.cpp` | only used | - |
| `0x4278a8` | start the films | `src/port/media_film.cpp` | 77 | 0 |
| `0x4278e4` | end the films | `src/port/screens_trial.cpp` | 70 | 0 |
| `0x42791c` | palette of a film | `src/port/media_film.cpp` | 3419 | 0 |
| `0x427bc4` | play a film | `src/port/media_film.cpp` | 2103 | 0 |
| `0x427fd0` | start the levels | `src/port/screens_trial.cpp` | 1405 | 0 |
| `0x4281c4` | write the state of a level | `src/port/levels_state.cpp` | 1838 | 0 |
| `0x428428` | read the state of a level | `src/port/levels_state.cpp` | 619 | 0 |
| `0x42875c` | read a level | `src/port/levels_reader.cpp` | 626 | 0 |
| `0x428ff4` | enter a level | `src/port/screens_trial.cpp` | 7 | 0 |
| `0x4294b4` | leave the level | `src/port/screens_trial.cpp` | 117 | 0 |
| `0x429558` | list the saved games | `src/port/screens_trial.cpp` | 36 | 0 |
| `0x4297d8` | dialog for saving | `src/port/levels_play.cpp` | 1200 | 0 |
| `0x42985c` | dialog for loading | `src/port/levels_play.cpp` | 1200 | 0 |
| `0x4298b8` | dialog for options | `src/port/levels_play.cpp` | 120 | 0 |
| `0x4298c0` | save a game | `src/port/levels_saves.cpp` | 37 | 0 |
| `0x429ad8` | enter a saved level | `src/port/screens_trial.cpp` | 19 | 0 |
| `0x429de8` | outline of the map | `src/port/levels_geometry.cpp` | 12235 | 0 |
| `0x42a348` | follow an object | `src/port/script_places.cpp` | 10219 | 0 |
| `0x42a354` | follow an object too | `src/port/script_places.cpp` | 542 | 0 |
| `0x42a37c` | stop following an object | `src/port/script_places.cpp` | 40587 | 0 |
| `0x42a3f0` | end the levels | `src/port/screens_trial.cpp` | 242 | 0 |
| `0x42a910` | camera | `src/port/camera.cpp` | 56298 | 0 |
| `0x42b11c` | step of the level | `src/port/screens_trial.cpp` | 18000 | 0 |
| `0x42b590` | draw the map | `src/port/drawing.cpp` | 1292 | 0 |
| `0x42b71c` | keep the next level | `src/port/script_media.cpp` | 688 | 0 |
| `0x42ba4c` | show how much is loaded | `src/port/screens_loading.cpp` | 10252 | 0 |
| `0x42bb8c` | wait after loading | `src/port/screens_loading.cpp` | 8 | 0 |
| `0x42bdc0` | begin to show the loading | `src/port/screens_loading.cpp` | 28 | 0 |
| `0x42c008` | find the size of a level | `src/port/screens_trial.cpp` | 26 | 0 |
| `0x42c310` | nothing | `src/port/messages.cpp` | only used | - |
| `0x42c314` | start the devices | `src/port/media_start.cpp` | 147 | 0 |
| `0x42c384` | end the devices | `src/port/screens_trial.cpp` | 140 | 0 |
| `0x42c3d0` | set what follows the focus | `src/port/media_start.cpp` | 3738 | 0 |
| `0x42c414` | change of the focus | `src/port/messages.cpp` | only used | - |
| `0x42c49c` | may devices be used | `src/port/media_start.cpp` | 35 | 0 |
| `0x42c4a4` | use the devices | `src/port/media_start.cpp` | 2471 | 0 |
| `0x42c4e4` | leave the devices | `src/port/media_start.cpp` | 2471 | 0 |
| `0x42c770` | use DirectInput | `src/port/media_start.cpp` | 2471 | 0 |
| `0x42c7d8` | leave DirectInput | `src/port/media_start.cpp` | 1267 | 0 |
| `0x42c818` | DirectInput | `src/port/media_start.cpp` | 4284 | 0 |
| `0x42c820` | start the sharing | `src/port/media_start.cpp` | 147 | 0 |
| `0x42c9fc` | end the sharing | `src/port/media_start.cpp` | 140 | 0 |
| `0x42cb2c` | set the window | `src/port/media_start.cpp` | 357 | 0 |
| `0x42cbe4` | use the window | `src/port/media_start.cpp` | 2478 | 0 |
| `0x42cc60` | leave the window | `src/port/media_start.cpp` | 2478 | 0 |
| `0x42ccd0` | set the instance | `src/port/media_start.cpp` | 357 | 0 |
| `0x42cd6c` | use the instance | `src/port/media_start.cpp` | 2835 | 0 |
| `0x42cde8` | leave the instance | `src/port/media_start.cpp` | 2828 | 0 |
| `0x42ce60` | is it the only run | `src/port/media_start.cpp` | 357 | 0 |
| `0x42cec0` | end the only instance | `src/port/screens_trial.cpp` | 140 | 0 |
| `0x42d158` | make a buffer | `src/port/screens_canvas.cpp` | 11 | 0 |
| `0x42d17c` | lock the target for scripts | `src/port/screens_canvas.cpp` | 20916 | 0 |
| `0x42d8b4` | start the screen | `src/port/screens_canvas.cpp` | only used | - |
| `0x42dad0` | window procedure | `src/port/screens_canvas.cpp` | only used | - |
| `0x42e55c` | open the screen | `src/port/screens_canvas.cpp` | 10 | 0 |
| `0x42e668` | close the display | `src/port/screens_trial.cpp` | only used | - |
| `0x42e77c` | show the next picture | `src/port/screens_canvas.cpp` | 257824 | 0 |
| `0x42ea6c` | drop a buffer after use | `src/port/screens_canvas.cpp` | 20 | 0 |
| `0x42eb8c` | copy the picture | `src/port/screens_canvas.cpp` | 4 | 0 |
| `0x42ece4` | repeat the picture | `src/port/screens_trial.cpp` | 22 | 0 |
| `0x42eddc` | lock to draw | `src/port/screens_trial.cpp` | 9295 | 0 |
| `0x42ede4` | lock a buffer to draw | `src/port/screens_canvas.cpp` | 3538014 | 0 |
| `0x42ee94` | unlock the target | `src/port/screens_canvas.cpp` | 30207 | 0 |
| `0x42ee9c` | unlock a buffer after drawing | `src/port/screens_canvas.cpp` | 3538006 | 0 |
| `0x42ef1c` | draw to the screen again | `src/port/screens_canvas.cpp` | 29 | 0 |
| `0x42ef30` | draw to another buffer | `src/port/screens_canvas.cpp` | 42 | 0 |
| `0x42ef50` | to the screen's colours | `src/port/resources_pictures.cpp` | 10028 | 0 |
| `0x42efbc` | unpack a row | `src/port/resources_pictures.cpp` | 10817 | 0 |
| `0x42f10c` | load a TGA | `src/port/resources_pictures.cpp` | 10100 | 0 |
| `0x42f3f8` | load an RLE | `src/port/resources_pictures.cpp` | 16173 | 0 |
| `0x42f454` | load a sprite | `src/port/resources_pictures.cpp` | 16102 | 0 |
| `0x42f4b0` | load an old sprite | `src/port/resources_pictures.cpp` | 864 | 0 |
| `0x42f52c` | kind of a picture | `src/port/resources_pictures.cpp` | 10333 | 0 |
| `0x42f5b0` | load a picture file | `src/port/screens_trial.cpp` | 9664 | 0 |
| `0x42f5f0` | load a picture by its name | `src/port/resources_pictures.cpp` | 10222 | 0 |
| `0x42f628` | load a picture | `src/port/resources_pictures.cpp` | 16874 | 0 |
| `0x42f648` | load a palette | `src/port/resources_pictures.cpp` | 480 | 0 |
| `0x42f6ac` | make a surface | `src/port/resources_pictures.cpp` | 480 | 0 |
| `0x42f718` | drop a picture | `src/port/screens_drawing.cpp` | 30769 | 0 |
| `0x42f748` | copy a surface | `src/port/resources_pictures.cpp` | 480 | 0 |
| `0x42f790` | load a font | `src/port/screens_drawing.cpp` | 20 | 0 |
| `0x42f938` | load a plain font | `src/port/screens_drawing.cpp` | 10 | 0 |
| `0x42fbb8` | free a font | `src/port/screens_drawing.cpp` | 9 | 0 |
| `0x42fbd4` | width of a text | `src/port/screens_drawing.cpp` | 15232 | 0 |
| `0x42fc0c` | draw a text | `src/port/screens_drawing.cpp` | 36212 | 0 |
| `0x42fcf8` | set a pixel | `src/port/resources_pictures.cpp` | 587756 | 0 |
| `0x42fd48` | draw a line | `src/port/screens_drawing.cpp` | 11000 | 0 |
| `0x42fe80` | draw a picture | `src/port/screens_drawing.cpp` | 51710 | 0 |
| `0x42fea0` | draw a box | `src/port/screens_drawing.cpp` | 10197 | 0 |
| `0x42ffb0` | cut out a picture | `src/port/screens_drawing.cpp` | 12174 | 0 |
| `0x430054` | draw a buffer scaled | `src/port/screens_drawing.cpp` | 15000 | 0 |
| `0x4301b8` | make a scaled picture | `src/port/screens_drawing.cpp` | 12002 | 0 |
| `0x430270` | start the lists of pieces | `src/port/screens_drawing.cpp` | only used | - |
| `0x430328` | end the pieces | `src/port/screens_trial.cpp` | only used | - |
| `0x4304a8` | put a piece into the picture | `src/port/drawing.cpp` | shown by `0x4315e4` | - |
| `0x430910` | draw an image as it is | `src/port/drawing.cpp` | 4963 | 0 |
| `0x430960` | draw an image | `src/port/drawing.cpp` | 248913 | 0 |
| `0x4315e4` | paint the picture | `src/port/drawing.cpp` | 1948 | 0 |
| `0x431744` | empty the picture | `src/port/drawing.cpp` | shown by `0x4315e4` | - |
| `0x4321c8` | start the joysticks | `src/port/media_start.cpp` | 7 | 0 |
| `0x432230` | end the joystick | `src/port/screens_trial.cpp` | 140 | 0 |
| `0x43227c` | read the joystick | `src/port/screens_trial.cpp` | 477 | 0 |
<!-- end of counts -->

"Proven equal" means compared at least once and never different. The five functions with 0 comparisons above record and replay the
movements of the mouse, which only the original's command-line options `-r` and `-w` ask for; `ijh-native` does not offer these.

The pieces between the known functions were searched for calls and pointers from anywhere in the program. What is left there is code that nothing refers
to, tables and padding. Two of the 196 script operations have no version of ours, `IOOPENFILE` and `SCREENSHOT`: none of the 166 script modules uses them.
A call of a function that does not exist ends the game with a message in the log.

## How a function is proven

`ijh-reference` with `IJH_PORT=compare` runs both versions of a function from the same state and then compares everything the program can write, about
860 KB, and the result. At the first call it also tries up to 5000 varied situations, so that branches are compared which play rarely reaches. A
difference, or a run without any comparison, makes the program end with an error. While the original runs for a comparison, everything it calls is
original too; rewritten parts of it are compared by themselves on the way. `IJH_PORT=original` switches all rewritten functions off.

Not compared: memory that other threads of the program write at any time and scratch memory of the C library (listed in `src/port/port.cpp`), and
the stack. Some functions have a comparison of their own (`prove` in `src/port/port.h`):
- Drawing keeps its lines in our own structures. The pieces of every image and all finished pixels are compared, also for invented images and piles.
- Functions that use the heap or files write a journal, and both versions get the same blocks (`resources_journal.h`).
- Script operations and dialogs run as a rehearsal first, in which calls to the outside are only noted and answered (`script_rehearsal.h`).
- Functions that stop or start sounds find the same voices in both runs (`plays_sounds`).

Functions that play never calls are called by the comparison itself with invented situations. A few results of the original depend on memory it
never sets; the comparison accepts and counts them only if they are possible results of the same search.

## How the whole game is proven

The finished program, from a folder without `IJWIN.EXE` and the DLLs, against the original with the same input:

| What | Result |
|---|---|
| A recording of input in each of the 22 levels; state of all objects after every step | equal in all, 12,896 to 12,942 steps in 104, 501, 801 and 802, fewer elsewhere |
| Menus, options, saving, loading, inventory; pictures at the same moments | 33 of 33 equal |
| 12 of the 35 ways from a level to another, and one way there and back; states, first picture and inventory | equal |
| 32:9 picture and original width | same states |

The short recordings end early because the hero dies. The other ways between levels need conditions that the test does not set up; they use the same
operation. When the moment of a key press differs by one step, two runs of the original differ as well, so such runs are compared several times.
Not checked: sound and music by ear, and one continuous play through all levels.

## What we know about the original's arithmetic

- It calculates with 53-bit precision, so `double` gives the same results as its x87 code.
- It turns numbers into whole ones by cutting off the fraction.

## Mistakes of the original that we keep

They can be seen or change the game, so the rewrite has them too, each with a comment at its place.

- Light that is added leaves out the first pixels of a piece, reaches one pixel beyond it, and blue alone does not stay full when it overflows.
- A shadow exchanges its first four pixels in pairs.
- A filled piece under a transparent one gets the length and the color of the upper one.
- Whether an object is on the screen is decided with the wrong sign for two heights of its shadow.
- The search for a path does not look a second time at the point it took last from its list.
