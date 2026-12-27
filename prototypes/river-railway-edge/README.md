# Prototype: river, railway and a Borough's edge

Throwaway code for [Prototype: river, railway and a Borough's edge](https://github.com/ruediger-m/city-grammar/issues/75). It never goes into `main`.

**Question:** how do a river and a railway run through a Settlement, and what does a Borough look like where it ends?

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed.

**Answer:** the tab "What the owner chose", also in [chosen.jpg](chosen.jpg). The rules and values are in the ticket. The other tabs show the variants that were compared.

It is built on [the mixed Settlement's prototype](../mixed-settlement-plan), which has more on the parts not listed here.

- `index.html`: the page with the variants and the real places at the same scale
- `examples.js`: the Phases, river and railway of each variant, and the examples 5 and 7
- `obstacles.js`: new. The river and the railway as lines with a width, the land on each side of them, and the way a Main Street takes across or along them
- `growth.js`: Growth. New are the land behind the river and the railway, the station with its street, and the Surroundings of a Borough. `CityMix.generate({ seed, phases, river, rail, borough, beyond })` works without the page
- `draw.js`: the drawing
- `view3d.js`: new. A rough 3D view with plain boxes, for heights and the Surroundings only
- `reference/`: pictures of the real places, 2,000 × 2,000 m each. Map data © OpenStreetMap contributors, available under the Open Database License, see [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright)
- `clipper.js`: [Clipper](http://www.angusj.com) 6.4.2 for JavaScript, Boost Software License 1.0
- `tools/check.cjs`: checks many seeds, `node tools/check.cjs 1 20 example7`. `tools/checks.py` runs it for several variants at the same time
- `tools/shot.py`: puts several variants into one picture
- `tools/fetch.py`, `render.py`, `measure.py`: read the real places from OpenStreetMap, draw them and measure their rivers and railways
