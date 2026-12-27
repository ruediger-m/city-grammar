# Prototype: a mixed Settlement

Throwaway code for [Prototype: a mixed Settlement](https://github.com/ruediger-m/city-grammar/issues/28). It never goes into `main`.

**Question:** what should the 2D plan of a Settlement look like that grew in Phases through several Eras, and which rules steer its growth?

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed.

**Answer:** the tab "Chosen", also in [chosen.jpg](chosen.jpg). The rules and values are in the ticket. The other tabs show the variants that were compared. Tabs 1 to 9 came before the calmer outline of tab 10, which now applies to them too, except in tab 1 and variant W.

- `index.html`: the page with the variants and the real places at the same scale
- `examples.js`: the Phases of each variant
- `growth.js`: the new part. Growth, the split into Districts, Amenities, and what holds the three Eras together. `CityMix.generate({ seed, phases })` works without the page
- `pre-industrial.js`, `gruenderzeit.js`, `contemporary.js`: copies of the three Era prototypes, changed where they have to fit an outline from Growth
- `values.js`: the forms of the first Phase
- `draw.js`: the drawing, with a view by Eras, by storeys and at a slant
- `reference/`: pictures of the real places, 1,700 × 1,700 m each. Map data © OpenStreetMap contributors, available under the Open Database License, see [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright)
- `clipper.js`: [Clipper](http://www.angusj.com) 6.4.2 for JavaScript, Boost Software License 1.0
- `tools/check.cjs`: checks many seeds for overlaps, buildings on streets or on older land, left-out Amenities and missed target numbers, `node tools/check.cjs 1 20 town`
- `tools/limit.cjs`: how much land the Amenities take in Districts of several sizes
