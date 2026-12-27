// PROTOTYPE. The variants on the page and the Settlements for tools/check.cjs
(function (root) {
const vil = [{ form: 'large', target: 150 }, { target: 120, kinds: { village_edge: 1 } }, { target: 100, kinds: { village_edge: 1 } }];
const mix = { tenements: .45, rows: .4, villas: .15 }, town = x => [{ form: 'grown', target: 130, rank: 1 }, { target: 900, kinds: mix, ...x }];
const bor = (a, b) => [{ form: 'green', target: 22 }, { target: 700, kinds: { tenements: .8, rows: .2 }, grow: 'along', ...a }, { target: 350, kinds: { inner_city: .5, apartments: .5 }, ...b }];
root.EXAMPLES = { village: { phases: vil }, town: { phases: town({ grow: 'along' }) }, borough: { borough: true, phases: bor() } };
root.TABS = {
  growth: { name: '1 Growth, B but softer', m: 1300, ref: 'naumburg', v: [
    { id: 'B1', t: 'Softer', d: 'Along the Main Streets the town reaches 10 % further than on average, between them 10 % less.', o: { phases: town({ grow: 'along' }) } },
    { id: 'B2', t: 'Softest', d: 'Only 5 % further and 5 % less.', o: { soft: .05, phases: town({ grow: 'along' }) } }] },
  kinds: { name: '2 How a Phase splits', m: 1300, ref: 'wittenberge', mode: 'parts', v: [
    { id: 'D', t: 'Each side has its District Kind', d: 'Going round the town: first tenements, then rows, then villas. Each is one connected District.', o: { phases: town({ grow: 'along', split: 'sides' }) } },
    { id: 'E', t: 'Dense inside, open outside', d: 'Tenements next to the old centre, rows behind them, villas at the outer edge.', o: { phases: town({ grow: 'along', split: 'bands' }) } }] },
  village: { name: '3 Old village, new edge', m: 900, ref: 'karlsdorf', mode: 'eras', v: [
    { id: 'F', t: 'Streets in loops', d: 'As chosen for the Contemporary village edge: a street that goes in and comes back. Odd-shaped land makes odd loops.', o: { phases: vil } },
    { id: 'G', t: 'Plain rows', d: 'The same two Phases, but with long straight Blocks, two Lots deep.', o: { phases: vil.map((p, i) => i ? { ...p, edge: 'rows' } : p) } }] },
  borough: { name: '4 Borough with a village', m: 1500, ref: 'rixdorf', mode: 'eras', v: [
    { id: 'H', t: 'The city grew all round the village', d: 'A village of 22, then 700 Main Buildings of the Gründerzeit on every side, then a Contemporary quarter.', o: { borough: true, phases: bor() } },
    { id: 'I', t: 'The city came from one side', d: 'The same three Phases, but the Gründerzeit lies on some sides only.', o: { borough: true, phases: bor({ grow: 'side' }) } }] },
  tips: { name: '5 Pointed Blocks', m: 300, ref: 'rixdorf', mode: 'parts', v: [
    { id: 'J', t: 'Built up to the point', d: 'Houses follow both streets into the sharp corner.', at: 'tip', o: { phases: town({ grow: 'along' }) } },
    { id: 'K', t: 'The point stays open', d: 'Where the Block is less than 24 m wide, the point becomes a small square.', at: 'tip', o: { tips: 'square', phases: town({ grow: 'along' }) } }] },
  park: { name: '6 Where the park lies', m: 900, mode: 'eras', v: [
    { id: 'L', t: 'Towards the open land', d: 'The park of the Contemporary quarter lies at the outer edge.', at: 'park', o: { borough: true, phases: bor(0, { park: 'edge' }) } },
    { id: 'M', t: 'Towards the older quarter', d: 'The park lies between the Gründerzeit and the Contemporary quarter, so both use it.', at: 'park', o: { borough: true, phases: bor(0, { park: 'old' }) } },
    { id: 'N', t: 'Inside the new quarter', d: 'The park lies between two of the new Districts.', at: 'park', o: { borough: true, phases: bor(0, { park: 'side' }) } }] },
  height: { name: '7 How high', m: 800, mode: 'slant', v: [
    { id: 'O', t: 'Village', d: 'Up to 500 Main Buildings.', o: { phases: vil } },
    { id: 'P', t: 'Small town', d: 'Up to 2,000 Main Buildings.', o: { phases: town({ grow: 'along' }) } },
    { id: 'Q', t: 'Middle-sized town', d: 'The same Phase, but as if the town had more than 2,000 Main Buildings.', o: { phases: town({ grow: 'along', rank: 2 }) } },
    { id: 'R', t: 'Borough: counts as a big city', d: 'The village keeps its low houses.', o: { borough: true, phases: bor() } }] } };
root.REFS = { naumburg: ['Naumburg an der Saale', 'Old centre inside a ring of green, Gründerzeit streets and villas around it.'], wittenberge: ['Wittenberge', 'A small industrial town: Gründerzeit grids between old roads.'], karlsdorf: ['Karlsdorf', 'Old village streets in the middle, single-family areas of several decades around them.'], rixdorf: ['Berlin, Rixdorf', 'The village green (Richardplatz) is the long green shape in the middle, inside dense tenements.'] };
if (typeof module !== 'undefined') module.exports = root.EXAMPLES;
})(typeof window !== 'undefined' ? window : globalThis);
