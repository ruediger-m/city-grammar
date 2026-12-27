// PROTOTYPE. The variants on the page and the Settlements for tools/check.cjs
(function (root) {
const vil = [{ form: 'large', target: 150 }, { target: 120, kinds: { village_edge: 1 } }, { target: 100, kinds: { village_edge: 1 } }];
const mix = { tenements: .45, rows: .4, villas: .15 }, town = x => [{ form: 'grown', target: 130, rank: 1 }, { target: 900, kinds: mix, ...x }];
const bor = (a, b) => [{ form: 'green', target: 22 }, { target: 700, kinds: { tenements: .8, rows: .2 }, grow: 'along', ...a }, { target: 350, kinds: { inner_city: .5, apartments: .5 }, ...b }];
root.EXAMPLES = { village: { phases: vil }, town: { phases: town({ grow: 'along' }) }, borough: { borough: true, phases: bor() } };
const small5 = [{ form: 'grown', target: 130, rank: 1 }, ...Array.from({ length: 5 }, () => ({ target: 140, kinds: { tenements: .6, rows: .4 } }))];
const before = { ragged: .16, soft: .1, taper: 1, dMin: 170, dMax: 520 }, crescent = { taper: .3, dMin: 170, dMax: 230 };
root.TABS = {
  chosen: { name: 'Chosen', m: 1500, mode: 'parts', names: 0, v: [
    { id: '1', t: 'Village with a new edge', d: 'A village of 150, then 120 and 100 at the edge.', seed: 6, o: { phases: vil } },
    { id: '2', t: 'Small town', d: 'An old centre of 130, then 900 of the Gründerzeit in three District Kinds.', seed: 3, o: { phases: town() } },
    { id: '3', t: 'Borough with a village inside', d: 'A village of 22, then 700 of the Gründerzeit, then 350 Contemporary ones.', seed: 6, o: { borough: true, phases: bor() } }] },
  growth: { name: '1 Growth, B but softer', m: 1300, ref: 'naumburg', v: [
    { id: 'B1', t: 'Softer', d: 'Along the Main Streets the town reaches 10 % further than on average, between them 10 % less. Later made calmer, see tab 10.', o: { ...before, phases: town() } },
    { id: 'B2', t: 'Softest', d: 'Only 5 % further and 5 % less.', o: { ...before, soft: .05, phases: town({ grow: 'along' }) } }] },
  kinds: { name: '2 How a Phase splits', m: 1300, ref: 'wittenberge', mode: 'parts', v: [
    { id: 'D', t: 'Each side has its District Kind', d: 'Going round the town: first tenements, then rows, then villas. Each is one connected District.', o: { phases: town({ grow: 'along', split: 'sides' }) } },
    { id: 'E', t: 'Dense inside, open outside', d: 'Tenements next to the old centre, rows behind them, villas at the outer edge.', o: { phases: town({ grow: 'along', split: 'bands' }) } }] },
  village: { name: '3 Old village, new edge', m: 900, ref: 'karlsdorf', mode: 'eras', v: [
    { id: 'F', t: 'Streets in loops', d: 'As chosen for the Contemporary village edge: a street that goes in and comes back. Odd-shaped land makes odd loops.', o: { phases: vil.map((p, i) => i ? { ...p, edge: 'loops' } : p) } },
    { id: 'G', t: 'Plain rows', d: 'The same two Phases, but with long straight Blocks, two Lots deep.', o: { phases: vil } }] },
  borough: { name: '4 Borough with a village', m: 1500, ref: 'rixdorf', mode: 'eras', v: [
    { id: 'H', t: 'The city grew all round the village', d: 'A village of 22, then 700 Main Buildings of the Gründerzeit on every side, then a Contemporary quarter.', o: { borough: true, phases: bor() } },
    { id: 'I', t: 'The city came from one side', d: 'The same three Phases, but the Gründerzeit lies on some sides only.', o: { borough: true, phases: bor({ grow: 'side' }) } }] },
  tips: { name: '5 Pointed Blocks', m: 300, ref: 'rixdorf', mode: 'parts', v: [
    { id: 'J', t: 'Built up to the point', d: 'Houses follow both streets into the sharp corner.', at: 'tip', o: { tips: 'built', phases: town({ grow: 'along' }) } },
    { id: 'K', t: 'The point stays open', d: 'Where the Block is less than 24 m wide, the point becomes a small square.', at: 'tip', o: { tips: 'square', phases: town({ grow: 'along' }) } }] },
  park: { name: '6 Where the park lies', m: 900, mode: 'eras', v: [
    { id: 'L', t: 'Towards the open land', d: 'The park of the Contemporary quarter lies at the outer edge.', at: 'park', o: { borough: true, phases: bor(0, { park: 'edge' }) } },
    { id: 'M', t: 'Towards the older quarter', d: 'The park lies between the Gründerzeit and the Contemporary quarter, so both use it.', at: 'park', o: { borough: true, phases: bor(0, { park: 'old' }) } },
    { id: 'N', t: 'Inside the new quarter', d: 'The park lies between two of the new Districts.', at: 'park', o: { borough: true, phases: bor(0, { park: 'side' }) } }] },
  height: { name: '7 How high', m: 800, mode: 'slant', v: [
    { id: 'O', t: 'Village', d: 'Up to 500 Main Buildings.', o: { phases: vil } },
    { id: 'P', t: 'Small town', d: 'Up to 2,000 Main Buildings.', o: { phases: town({ grow: 'along' }) } },
    { id: 'Q', t: 'Middle-sized town', d: 'The same Phase, but as if the town had more than 2,000 Main Buildings.', o: { phases: town({ grow: 'along', rank: 2 }) } },
    { id: 'R', t: 'Borough: counts as a big city', d: 'The village keeps its low houses.', o: { borough: true, phases: bor() } }] },
  count: { name: '8 Counting schools and squares', m: 1500, mode: 'parts', names: 1, v: [
    { id: 'S', t: 'Each Phase counts only itself', d: 'As decided so far. An old centre and five Phases of 140: every Phase rounds down to nothing.', o: { count: 'phase', phases: small5 } },
    { id: 'T', t: 'The Settlement counts what it has', d: 'The same six Phases. The parts add up, so a school comes with the Phase that makes it due.', o: { phases: small5 } }] },
  church: { name: '9 Town church and old centre', m: 260, bar: 50, ref: 'naumburg', mode: 'parts', v: [
    { id: 'U', t: 'Grown old centre', d: 'Church about 44 × 22 m in a churchyard of 1,800 m².', o: { phases: [{ form: 'grown', target: 130, rank: 1 }] } },
    { id: 'V', t: 'Planned old centre', d: 'The church stands inside the rows, next to the market.', o: { phases: [{ form: 'planned', target: 130, rank: 1 }] } }] },
  round: { name: '10 Rounder Borough', m: 1500, ref: 'rixdorf', mode: 'eras', v: [
    { id: 'W', t: 'As it was', d: 'The last Phase takes as few sides as possible and sticks out.', seed: 1, o: { ...before, borough: true, phases: bor() } },
    { id: 'X', t: 'Closed ring', d: 'The last Phase goes all round, in a thinner ring. The whole outline is calmer.', seed: 1, o: { borough: true, phases: bor() } },
    { id: 'Y', t: 'Crescent', d: 'The last Phase covers part of the way round, at most 230 m deep, and gets thinner towards its ends.', seed: 1, o: { ...crescent, borough: true, phases: bor() } }] } };
root.REFS = { naumburg: ['Naumburg an der Saale', 'Old centre inside a ring of green, Gründerzeit streets and villas around it.'], wittenberge: ['Wittenberge', 'A small industrial town: Gründerzeit grids between old roads.'], karlsdorf: ['Karlsdorf', 'Old village streets in the middle, single-family areas of several decades around them.'], rixdorf: ['Berlin, Rixdorf', 'The village green (Richardplatz) is the long green shape in the middle, inside dense tenements.'] };
if (typeof module !== 'undefined') module.exports = root.EXAMPLES;
})(typeof window !== 'undefined' ? window : globalThis);
