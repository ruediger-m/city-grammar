// The variants on the page. The check in tools/ uses the same list.
(function (root) {
const small = { reach: 0, target: 22 }, big = { target: 150, form: 'crossing', reach: 190, arms: 5, stagger: 62, armsBuilt: .9, junction: 55, gapStreets: 66, snap: 28, main: 15, lane: 9, farmsMain: .62, farmsLane: .16, cottageW: 15, depthOut: 55, churchOff: 42 };
const town = { town: true, target: 130, series: 'town', main: 8, lane: 6.2, alley: 4, sample: 2.2, lotD: 32, depthOut: 27, minLot: 4, cornerMain: 9, cornerSide: 8, minBlock: 120, snap: 15 };
root.VARIANTS = {
  small: { name: '1 Village of 20', refs: ['marzahn', 'hochstedt'], m: 390, v: [
    { id: 'A', t: 'Around a green', d: 'The road forks, runs round a long green and joins again. Church and pond stand on the green, the farms outside it.', o: { ...small, form: 'green', greenL: 240, greenW: 44, arm: 40, farmsMain: .82 } },
    { id: 'B', t: 'Along one road', d: 'Two rows of farms on one bent road. The church stands in the middle, where a field lane leaves.', o: { ...small, form: 'road', roadL: 290, farmsMain: .8 } },
    { id: 'C', t: 'Around a crossing', d: 'Three crooked lanes meet at the church. Farms near the middle, cottages further out.', o: { ...small, form: 'crossing', arms: 3, reach: 115, grow: false, farmsMain: .8, farmR: 95, armsBuilt: .85, churchOff: 38 } }] },
  large: { name: '2 Village of 150', refs: ['merklingen'], m: 680, v: [
    { id: 'D', t: 'Grown lanes', d: 'Lanes branch off the old roads, bend at random and end where they meet another lane.', o: { ...big } },
    { id: 'E', t: 'Lanes that follow the centre', d: 'As D, but every lane is pulled either round the centre or straight away from it, and most open ends are joined.', o: { ...big, guide: .9, deadEnds: .15, link: 150 } },
    { id: 'F', t: 'Few lanes, deep land', d: 'As D, but with half as many lanes. Large Blocks keep gardens in the middle.', o: { ...big, junction: 120, gapStreets: 100, reach: 255 } }] },
  town: { name: '3 Old town centre', refs: ['alsfeld', 'freudenberg'], m: 300, v: [
    { id: 'G', t: 'Grown around the market', d: 'Old roads meet at a crooked market. Narrow lanes grow between them, and the church stands behind the market.', o: { ...town, form: 'crossing', market: true, reach: 92, arms: 4, armsBuilt: 1, junction: 46, gapStreets: 46, guide: .5, ring: .86, oval: 1.25, lotW: 8.7, wideShare: .16, open: .09, houseD: 11, rears: .7 } },
    { id: 'H', t: 'Between two gates', d: 'The through road splits into three arms and joins again. Market and church lie between the arms.', o: { ...town, form: 'spindle', townL: 200, armGap: 48, spArms: 3 } },
    { id: 'I', t: 'Planned at one go', d: 'Three parallel streets with houses of one size, two Lots deep between them. The market is a piece left open.', o: { ...town, form: 'planned', rows: 3, rowGap: 37, townL: 165, cross: 84, lotVary: .08, wideShare: .03, bend: .4, uneven: .1, gapShare: 1, gapW: 1.7, wings: .3, open: .02 } }] },
  yards: { name: '4 Farmyards', refs: ['hochstedt', 'marzahn'], m: 200, v: [
    { id: 'J', t: 'Mixed yards', d: 'Yards closed on three sides, hooks of house and barn, a few closed on four sides, a few loose ones. Six in ten closed yards are joined to one building.', o: { ...small, form: 'green', greenL: 240, greenW: 44, arm: 40, farmsMain: .82 } },
    { id: 'K', t: 'Mostly closed yards', d: 'House and stable face each other and the barn closes the back. Most are joined to one building, as in Hochstedt.', o: { ...small, form: 'green', greenL: 240, greenW: 44, arm: 40, farmsMain: .82, yards: 'closed', joined: .8 } },
    { id: 'L', t: 'Loose yards', d: 'House, barn and stable stand apart without a fixed order.', o: { ...small, form: 'green', greenL: 240, greenW: 44, arm: 40, farmsMain: .82, yards: 'loose' } }] } };
const V = root.VARIANTS; V.chosen = { name: '5 Chosen', refs: [], m: 520, v: [...V.small.v, V.large.v[1], V.town.v[0], V.town.v[2]] };
if (typeof module !== 'undefined') module.exports = root.VARIANTS;
})(typeof window !== 'undefined' ? window : globalThis);
