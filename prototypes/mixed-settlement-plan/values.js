// PROTOTYPE. The chosen forms of the first Phase, copied from prototype/pre-industrial-plan
(function (root) {
const small = { reach: 0 }, big = { form: 'crossing', reach: 190, arms: 5, stagger: 62, armsBuilt: .9, junction: 55, gapStreets: 66, snap: 28, main: 15, lane: 9, farmsMain: .62, farmsLane: .16, cottageW: 15, depthOut: 55, churchOff: 42, guide: .9, deadEnds: .15, link: 150 };
const town = { town: true, series: 'town', main: 8, lane: 6.2, alley: 4, sample: 2.2, lotD: 32, depthOut: 27, minLot: 4, cornerMain: 9, cornerSide: 8, minBlock: 120, snap: 15 };
root.VARIANTS = {
  green: { ...small, form: 'green', greenL: 240, greenW: 44, arm: 40, farmsMain: .82 }, road: { ...small, form: 'road', roadL: 290, farmsMain: .8 }, crossing: { ...small, form: 'crossing', arms: 3, reach: 115, grow: false, farmsMain: .8, farmR: 95, armsBuilt: .85, churchOff: 38 }, large: big,
  grown: { ...town, form: 'crossing', market: true, reach: 92, arms: 4, armsBuilt: 1, junction: 46, gapStreets: 46, guide: .5, ring: .86, oval: 1.25, lotW: 8.7, wideShare: .16, open: .09, houseD: 11, rears: .7 }, planned: { ...town, form: 'planned', rows: 3, rowGap: 37, townL: 165, cross: 84, lotVary: .08, wideShare: .03, bend: .4, uneven: .1, gapShare: 1, gapW: 1.7, wings: .3, open: .02 } };
if (typeof module !== 'undefined') module.exports = root.VARIANTS;
})(typeof window !== 'undefined' ? window : globalThis);
