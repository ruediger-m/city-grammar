// PROTOTYPE. The variants on the page and the Settlements for tools/check.cjs
(function (root) {
const vil = [{ form: 'large', target: 150 }, { target: 120, kinds: { village_edge: 1 } }, { target: 100, kinds: { village_edge: 1 } }];
const mix = { tenements: .45, rows: .4, villas: .15 }, town = x => [{ form: 'grown', target: 130, rank: 1 }, { target: 900, kinds: mix, ...x }];
const bor = (a, b) => [{ form: 'green', target: 22 }, { target: 700, kinds: { tenements: .8, rows: .2 }, ...a }, { target: 350, kinds: { inner_city: .5, apartments: .5 }, ...b }];
root.EXAMPLES = { village: { phases: vil }, town: { phases: town() }, borough: { borough: true, phases: bor() } };
const one = [{ form: 'large', target: 150 }, { target: 120, kinds: { village_edge: 1 } }];
root.TABS = {
  growth: { name: '1 How a town grows', m: 1300, ref: 'naumburg', v: [
    { id: 'A', t: 'Evenly all round', d: 'The Gründerzeit Phase reaches about the same distance on every side of the old centre.', o: { phases: town({ grow: 'round' }) } },
    { id: 'B', t: 'Further along the Main Streets', d: 'The town reaches further out along the old roads and less far between them.', o: { phases: town({ grow: 'along' }) } },
    { id: 'C', t: 'On some sides only', d: 'The Phase takes as few sides as it needs. The old centre ends up at the edge, and a later Phase can fill the rest.', o: { phases: town({ grow: 'side' }) } }] },
  kinds: { name: '2 How a Phase splits', m: 1300, ref: 'wittenberge', mode: 'parts', v: [
    { id: 'D', t: 'Each side has its District Kind', d: 'Going round the town: first tenements, then rows, then villas. Each is one connected District.', o: { phases: town({ split: 'sides' }) } },
    { id: 'E', t: 'Dense inside, open outside', d: 'Tenements next to the old centre, rows behind them, villas at the outer edge.', o: { phases: town({ split: 'bands' }) } }] },
  village: { name: '3 Old village, new edge', m: 900, ref: 'karlsdorf', mode: 'eras', v: [
    { id: 'F', t: 'One new area', d: '120 new Main Buildings take one side of the village, because all round they would be less than one row of houses deep.', o: { phases: one } },
    { id: 'G', t: 'Two new areas, one after the other', d: '120, then 100 more. The second Phase picks a side of its own.', o: { phases: vil } }] },
  borough: { name: '4 Borough with a village', m: 1500, ref: 'rixdorf', mode: 'eras', v: [
    { id: 'H', t: 'The city grew all round the village', d: 'A village of 22, then 700 Main Buildings of the Gründerzeit on every side, then a Contemporary quarter.', o: { borough: true, phases: bor() } },
    { id: 'I', t: 'The city came from one side', d: 'The same three Phases, but the Gründerzeit lies on some sides only.', o: { borough: true, phases: bor({ grow: 'side' }) } }] },
  tips: { name: '5 Pointed Blocks', m: 300, ref: 'rixdorf', mode: 'parts', v: [
    { id: 'J', t: 'Built up to the point', d: 'Houses follow both streets into the sharp corner.', at: 'tip', o: { phases: town({ grow: 'round' }) } },
    { id: 'K', t: 'The point stays open', d: 'Where the Block is less than 24 m wide, the point becomes a small square.', at: 'tip', o: { tips: 'square', phases: town({ grow: 'round' }) } }] },
  park: { name: '6 Where the park lies', m: 900, mode: 'eras', v: [
    { id: 'L', t: 'Towards the open land', d: 'The park of the Contemporary quarter lies at the outer edge.', at: 'park', o: { borough: true, phases: bor(0, { park: 'edge' }) } },
    { id: 'M', t: 'Towards the older quarter', d: 'The park lies between the Gründerzeit and the Contemporary quarter, so both use it.', at: 'park', o: { borough: true, phases: bor(0, { park: 'old' }) } },
    { id: 'N', t: 'Inside the new quarter', d: 'The park lies between two of the new Districts.', at: 'park', o: { borough: true, phases: bor(0, { park: 'side' }) } }] },
  height: { name: '7 How high', m: 800, mode: 'slant', v: [
    { id: 'O', t: 'Village', d: 'Up to 500 Main Buildings.', o: { phases: vil } },
    { id: 'P', t: 'Small town', d: 'Up to 2,000 Main Buildings.', o: { phases: town({ grow: 'round' }) } },
    { id: 'Q', t: 'Middle-sized town', d: 'The same Phase, but as if the town had more than 2,000 Main Buildings.', o: { phases: town({ grow: 'round', rank: 2 }) } },
    { id: 'R', t: 'Borough: counts as a big city', d: 'The village keeps its low houses.', o: { borough: true, phases: bor() } }] } };
root.REFS = { naumburg: ['Naumburg an der Saale', 'Old centre inside a ring of green, Gründerzeit streets and villas around it.'], wittenberge: ['Wittenberge', 'A small industrial town: Gründerzeit grids between old roads.'], karlsdorf: ['Karlsdorf', 'Old village streets in the middle, single-family areas of several decades around them.'], rixdorf: ['Berlin, Rixdorf', 'The village green (Richardplatz) is the long green shape in the middle, inside dense tenements.'] };
if (typeof module !== 'undefined') module.exports = root.EXAMPLES;
})(typeof window !== 'undefined' ? window : globalThis);
