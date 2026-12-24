# Level inspector

The pages *Levels*, *Collision* and *Lighting* of `ijh-inspector` show a whole level on its map. How to start the program is in
[resource-inspector.md](resource-inspector.md), the file formats are in [resource-formats.md](resource-formats.md).

## Places

Positions are x and y on the floor and z upwards; a point appears on the map at (x, y - z). A click shows what is there, another click at the same place
shows what lies behind it. The details also list every place on the floor that is drawn at this pixel: one for each upper side that covers it, and the
open ground. The lists *Objects*, *Areas* and *Exits* lead to the same details; Enter on an exit opens the level behind it.

## Layers

| Layer | What it shows |
|---|---|
| Tiles, Grid | The picture of the map; borders and numbers of its tiles |
| Objects, Names | Every object with its animation, direction and frame; its script and number |
| Shadows | On the highest upper side of a solid area below the object, like in the game |
| Covering | Areas with a mask hide an object that is behind their back edge or lower than their upper side. This is the rule of the program |
| Masks | The parts of the map that can cover objects, a colour for each area |
| Solid, Trigger, Light areas | The areas as prisms from their lower to their upper height |
| Walkable | Upper sides of solid areas, coloured by height |
| Bodies, Feet | Collision cylinders; the point where an object stands and the way down to the floor |
| Way points | Points and links for walking characters |
| Point lights | Place, range (inner circle) and full reach (outer circle) |
| Start and exits | Start of the hero, exits, and where he arrives from other levels |
| Camera limits | The view never leaves this line |

## What is worked out and not read

- **Exits and entrances** are not in the level file. The inspector reads the scripts: `NEWLEVEL` inside of a test for the id of the area that the hero
  touches is an exit; positions set after a test of `PrevLevelExit` are entrances. In the known version 37 of the 41 exits are found this way. The others
  are in the list *Exits* with their line in the script.
- **Bodies** come from the frame of the animation. If it has none, the values are taken from the script that creates the object, and the details say so.
- **Height and depth** come from the masks and shapes of the areas. Ground without an area counts as height 0.
- **Objects** stand as in the level file. What scripts move or create later is not shown. The page *Saved games* shows a level as it was when it was saved.

## Lighting

The game lights objects, never the map. *Shading* gives every object the light of its place: ambient light or light area, its own light, and point lights.

*Enhanced* adds what the enhanced picture of ijh-native does: lights made by scripts (shots, fires, explosions) also fall on the ground, and shadows are
soft. The level's own lights are painted into the map, so they are not added again. *Test light* puts such a light where you click.

The ground can be the map, its height, its depth, or the brightness that an object of the size of a man would have at each place.
