# Prototype: the Pre-industrial plan

Throwaway code for [Prototype: the Pre-industrial plan](https://github.com/ruediger-m/city-grammar/issues/11). It never goes into `main`.

**Question:** what should the 2D plan of a Pre-industrial Settlement look like, and which rules make it?

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed.

**Answer:** the tab "5 Chosen", also in [chosen.jpg](chosen.jpg). The rules and values are in the ticket. The other tabs show all the variants.

- `index.html`: the page with the variants, the sliders and the real places at the same scale
- `variants.js`: the values of each variant
- `generator.js`: Growth, Streets, Blocks, Lots and Placement. `CityPrototype.generate(values)` works without the page
- `draw.js`: the drawing
- `reference/`: pictures of the real places, 700 × 700 m each. Map data © OpenStreetMap contributors, available under the Open Database License, see [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright)
- `clipper.js`: [Clipper](http://www.angusj.com) 6.4.2 for JavaScript, Boost Software License 1.0
- `tools/check.cjs`: checks many seeds for overlaps, buildings on a street and Lots without a street, `node tools/check.cjs 1 20`

## Measured on 26 December 2026

With small OpenStreetMap queries, as in [the research](https://github.com/ruediger-m/city-grammar/blob/research/pre-industrial/docs/research/pre-industrial.md#how-we-measured). It is today's state, so newer buildings are in the numbers. Three numbers are the lowest tenth, the middle and the highest tenth. A street is measured between the building lines on both sides.

| Place | Measured | Value |
|---|---|---|
| Alt-Marzahn | Grass of the green | 288 × 46 m, about 0.9 ha |
| | From house to house across the green | 24 m at one end, 64 to 68 m in the middle |
| Merklingen | Streets | 8 / 14 / 25 m |
| | Narrow lanes: Eberhardgasse, Rosengasse, Millergasse | 7, 8 and 10 m |
| | Between junctions | 19 / 53 / 144 m |
| | Blocks | 1.1 ha, about 150 × 75 m |
| | Buildings from 60 m², barns included | 15 per hectare, 32 % built on |
| Hochstedt | Streets | 8 / 13 / 26 m |
| | Between junctions | 31 / 63 / 77 m |
| Alsfeld | Market square | 48 × 29 m |
| | Streets | 3.5 / 7 / 16 m, main ones 7 m, narrow lanes 3 to 5 m |
| | Between junctions | 20 / 40 / 71 m |
| | Blocks | 2,500 m², about 70 × 38 m |
| | Buildings from 45 m² | 35 per hectare, 45 % built on, two thirds touch a neighbour |
| Freudenberg | Houses in the four rows | 7.5 × 11.7 m |
| | Streets | 7 to 8 m |
