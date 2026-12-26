# Prototype: the Gründerzeit plan

Throwaway code for [ticket 12](https://github.com/ruediger-m/city-grammar/issues/12). It never goes into `main`.

**Question:** what should the plan of a Gründerzeit District look like, and which rules make it?

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed.

**Answer:** the tab "4 Chosen", also in [chosen.jpg](chosen.jpg). The rules and values are in the ticket.

- `index.html`: the page with the variants, the sliders and the real places at the same scale
- `generator.js`: Streets, Blocks, Lots and Placement
- `draw.js`: the drawing
- `reference/`: pictures of the real places, 900 × 900 m each. Map data © OpenStreetMap contributors, available under the Open Database License, see [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright)
- `clipper.js`: [Clipper](http://www.angusj.com) 6.4.2 for JavaScript, Boost Software License 1.0
- `tools/check.cjs`: checks many seeds for gaps, overlaps and buildings outside their Block, `node tools/check.cjs 1 8`
