# Prototype: the Contemporary plan

Throwaway code for [Prototype: the Contemporary plan](https://github.com/ruediger-m/city-grammar/issues/13). It never goes into `main`.

**Question:** what should the plan of a Contemporary District look like, and which rules make it?

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed.

- `index.html`: the page with the variants, the sliders and the real places at the same scale
- `variants.js`: what each variant sets
- `generator.js`: Streets, Blocks, Lots and Placement. `CityPrototype.generate(options)` works on its own and returns the plan
- `draw.js`: the drawing
- `reference/`: pictures of the real places, 900 × 900 m each. Map data © OpenStreetMap contributors, available under the Open Database License, see [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright)
- `clipper.js`: [Clipper](http://www.angusj.com) 6.4.2 for JavaScript, Boost Software License 1.0. Copied from the Gründerzeit prototype
- `tools/check.cjs`: checks many seeds for overlaps, distances and Lots without a street or a house, `node tools/check.cjs 1 8`
- `tools/fetch.py`, `tools/render.py`, `tools/measure.py`: read, draw and measure the real places
