# Prototype: the 3D look of the buildings

Throwaway code for [Prototype: the 3D look of the buildings](https://github.com/ruediger-m/city-grammar/issues/14). It never goes into `main`.

**Question:** how should the buildings look in 3D, without textures?

**To look at it:** open this folder with Godot 4.6 or newer, or run `godot --path prototypes/building-look`. The buttons at the bottom switch the place, the direction (A, B, C) and each part of it on its own.

- `main.gd`: the page, the cameras, the single buildings and the screenshots
- `houses.gd`: what each kind of building looks like, its facade, roof and extras, and the churches
- `kit.gd`: walls with windows, and roofs as the lowest of several sloping planes
- `looks.gd`: the colours and the light
- `data/`: three Layouts from [the mixed Settlement prototype](https://github.com/ruediger-m/city-grammar/tree/prototype/mixed-settlement-plan/prototypes/mixed-settlement-plan)
- `tools/export-layout.html` and `tools/unpack.py`: how `data/` was made. The page has to lie in the folder of that prototype and be opened with `#0`, `#1` or `#2`
- `tools/sheet.py`, `tools/grid.py`: put screenshots next to each other
- `round1-*.jpg`: the three directions. `round2-*.jpg`: direction B with fresher colours, and the choices for roofs, windows, churches, trees and detail. `round2-simple.jpg`: only walls and roofs, as in the "simple" export

Screenshots: `godot --path . -- --shoot=out --looks=A,B,C --shots=old,town:10:-20:170:34:20:street`. A shot is a place, and then the point to look at, distance, height angle, direction and a name.

`--test` instead of `--shoot` presses every button once. `--shoot=out --looks=B --fps=borough` measures the frames per second with five Boroughs next to each other.

All models are made by this code. No pictures, fonts or models from others are used.
