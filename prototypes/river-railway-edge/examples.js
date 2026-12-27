// PROTOTYPE. The variants on the page and the Settlements for tools/check.cjs
(function (root) {
const vil = [{ form: 'large', target: 150 }, { target: 120, kinds: { village_edge: 1 } }, { target: 100, kinds: { village_edge: 1 } }];
const mix = { tenements: .45, rows: .4, villas: .15 }, town = x => [{ form: 'grown', target: 130, rank: 1 }, { target: 900, kinds: mix, ...x }];
const bor = (a, b) => [{ form: 'green', target: 22 }, { target: 700, kinds: { tenements: .8, rows: .2 }, grow: 'along', ...a }, { target: 350, kinds: { inner_city: .5, apartments: .5 }, ...b }];
root.EXAMPLES = { village: { phases: vil }, town: { phases: town({ grow: 'along' }) }, borough: { borough: true, phases: bor() } };
const small5 = [{ form: 'grown', target: 130, rank: 1 }, ...Array.from({ length: 5 }, () => ({ target: 140, kinds: { tenements: .6, rows: .4 } }))];
const before = { ragged: .16, soft: .1, taper: 1, dMin: 170, dMax: 520 }, crescent = { taper: .3, dMin: 170, dMax: 230 };
const river = x => ({ w: 60, ...x }), rail = x => ({ dist: 430, ...x });
const G = { bank: 'green', strip: 34, street: 9 }, Q = { bank: 'quay', strip: 17, street: 13 }, L = { bank: 'backs', strip: 7, street: 0 };
const cityRiver = x => river({ w: 50, dist: 400, ...Q, every: 330, ...x }), cityRail = x => rail({ dist: 470, w: 26, level: 'embankment', strip: 6, ...x });
root.TABS = { chosen: { name: 'What the owner chose', m: 2300, v: [] },
  bank: { name: '1 What lies on the bank', m: 1500, ref: 'nienburg', v: [
    { id: 'A', t: 'Backs of Lots', d: 'Gardens and courtyards reach the water where no Main Street runs.', o: { river: river(L), phases: town() } },
    { id: 'B', t: 'Green strip', d: 'A meadow about 25 m wide, then a street. The houses look across it to the water.', o: { river: river(G), phases: town() } },
    { id: 'C', t: 'Quay street', d: 'A street right on the water with a row of trees.', o: { river: river(Q), phases: town() } }] },
  bridge: { name: '2 When it crosses the river', m: 1700, ref: 'rinteln', v: [
    { id: 'D', t: 'Early', d: 'The far bank counts as 120 m further away.', o: { river: river({ ...G, pen: 120 }), phases: town() } },
    { id: 'E', t: 'Later', d: 'The far bank counts as 260 m further away.', o: { river: river({ ...G, pen: 260 }), phases: town() } },
    { id: 'F', t: 'Not yet', d: 'The far bank counts as 500 m further away. Only the bridge and the road are there.', o: { river: river({ ...G, pen: 500 }), phases: town() } }] },
  width: { name: '3 How wide', m: 1500, ref: 'nienburg', v: [
    { id: 'w1', t: 'Stream, 12 m', d: '', o: { river: river({ ...G, w: 12, strip: 18, bend: 60, step: 170, pen: 60, every: 260 }), phases: town() } },
    { id: 'w2', t: 'River, 45 m', d: '', o: { river: river({ ...G, w: 45 }), phases: town() } },
    { id: 'w3', t: 'Large river, 90 m', d: '', o: { river: river({ ...G, w: 90, pen: 380, every: 800, bend: 30 }), phases: town() } }] },
  pull: { name: '4 Growing towards the station', m: 1700, ref: 'luckenwalde', v: [
    { id: 'H', t: 'Not at all', d: 'The town grows evenly. The station street runs out to the railway.', o: { rail: rail({ dist: 560 }), pull: 0, phases: town() } },
    { id: 'I', t: 'A little', d: '35 % further towards the station.', o: { rail: rail({ dist: 560 }), pull: .35, phases: town() } },
    { id: 'J', t: 'Strongly', d: '80 % further towards the station.', o: { rail: rail({ dist: 560 }), pull: .8, phases: town() } }] },
  track: { name: '5 Beside the railway', m: 900, ref: 'wurzen', at: 'station', v: [
    { id: 'K', t: 'On the ground, backs of Lots', d: 'The railway is 12 m wide and has level crossings. Lots end at the track.', o: { rail: rail({ dist: 400 }), pull: .35, phases: town() } },
    { id: 'M', t: 'On the ground, streets beside it', d: 'A street on both sides of the railway.', o: { rail: rail({ dist: 400, bank: 'street', strip: 14, street: 10 }), pull: .35, phases: town() } },
    { id: 'N', t: 'On an embankment', d: '26 m wide and 5 m high, with a street under it at every crossing.', o: { rail: rail({ dist: 400, w: 26, strip: 4, level: 'embankment' }), pull: .35, phases: town() } }] },
  both: { name: '6 Borough with both', m: 1700, ref: 'moabit', v: [
    { id: 'P', t: 'River and railway on opposite sides', d: '', o: { borough: true, river: cityRiver(), rail: cityRail(), phases: bor() } },
    { id: 'R', t: 'Both close to the Centre', d: '', o: { borough: true, river: cityRiver({ dist: 280 }), rail: cityRail({ dist: 330 }), phases: bor() } },
    { id: 'S', t: 'The railway crosses the river', d: '', o: { borough: true, river: cityRiver({ dist: 300, angle: 0.4 }), rail: cityRail({ dist: 360, angle: 1.9 }), phases: bor() } }] },
  edge: { name: "7 A Borough's edge", m: 1900, ref: 'moabit', v: [
    { id: 'T', t: 'Only the streets run on', d: 'Main Streets, river and railway go on over plain grey. Smaller streets end after 70 m.', o: { borough: true, river: cityRiver({ dist: 280 }), rail: cityRail({ dist: 330 }), phases: bor() } },
    { id: 'U', t: 'Pale Blocks', d: 'One more ring of Blocks, without buildings, that fades out.', o: { borough: true, beyond: 'blocks', river: cityRiver({ dist: 280 }), rail: cityRail({ dist: 330 }), phases: bor() } },
    { id: 'V', t: 'Pale Blocks with buildings', d: 'The same ring, with plain grey buildings.', o: { borough: true, beyond: 'buildings', river: cityRiver({ dist: 280 }), rail: cityRail({ dist: 330 }), phases: bor() } }] } };
// round 2: what the owner chose in round 1
const R1 = { ...G, w: 45, pen: 260, look: 'rank' }, T1 = { dist: 430, w: 12, strip: 10, land: 32, look: 'rank' }, big = x => [{ form: 'grown', target: 130, rank: 1 }, { target: 900, kinds: mix, grow: 'along' }, { target: 1300, kinds: { apartments: .7, inner_city: .3 }, grow: 'along', ...x }];
const B1 = { borough: true, beyond: 'buildings', river: cityRiver({ dist: 280 }), rail: cityRail({ dist: 330 }), phases: bor() };
root.EXAMPLES.example5 = B1; root.EXAMPLES.example7 = { river: river(R1), rail: rail(T1), pull: .35, phases: big() };
Object.assign(root.TABS, {
  phases: { name: '8 The Eras one after another', m: 2300, v: [
    { id: 'e1', t: "130 Main Buildings, Pre-industrial", d: "The river is there. The railway is not built yet, but its land stays free.", o: { river: river(R1), rail: rail(T1), pull: .35, phases: big().slice(0, 1) } },
    { id: 'e2', t: "Plus 900 of the Gründerzeit", d: "Now a small town. The railway and the station come with this Phase.", o: { river: river(R1), rail: rail(T1), pull: .35, phases: big().slice(0, 2) } },
    { id: 'e3', t: "Plus 1,300 Contemporary ones", d: "Now a middle-sized town: quay and embankment, on the same land.", o: { river: river(R1), rail: rail(T1), pull: .35, phases: big() } }] },
  square: { name: '9 The station square', m: 520, v: [
    { id: 'q1', at: 'station', t: "No square", d: "The station stands right at a street.", o: { river: river(R1), rail: rail(T1), pull: .35, square: [27, 17], phases: town() } },
    { id: 'q2', at: 'station', t: "Small square, 54 × 52 m", d: "One row of trees, the station street ends here.", o: { river: river(R1), rail: rail(T1), pull: .35, square: [27, 52], phases: town() } },
    { id: 'q3', at: 'station', t: "Large square, 90 × 58 m", d: "The same with two small greens.", o: { river: river(R1), rail: rail(T1), pull: .35, square: [45, 58], phases: town() } }] },
  cross: { name: '10 Crossings in 3D', m: 900, v: [
    { id: 'x1', t: 'Bridge in a small town', d: 'Green slopes, water 3 m below the street, a flat bridge 1 m thick.', v3: { at: 'bridge', from: [-150, 120, 42], to: [0, 0], f: 1 }, o: { river: river(R1), rail: rail(T1), pull: .35, phases: big().slice(0, 2) } },
    { id: 'x2', t: 'Bridge in a Borough', d: 'Quay walls of stone, the same heights.', v3: { at: 'bridge', from: [-150, 120, 80], to: [0, 0], f: 1, beyond: 'boxes' }, o: B1 },
    { id: 'x3', t: 'Level crossing in a small town', d: 'Track, street and platforms on the ground.', v3: { at: 'crossing', back: 70, far: true, z: 15, f: 1 }, o: { river: river(R1), rail: rail(T1), pull: .35, phases: big().slice(0, 2) } },
    { id: 'x4', t: 'Embankment in a Borough', d: 'The track lies 5.5 m high. The street passes under it with 4.5 m of room.', v3: { at: 'crossing', back: 75, far: true, z: 11, toZ: 3, f: 1, beyond: 'boxes' }, o: B1 }] },
  edge3: { name: "11 A Borough's edge in 3D", m: 900, v: [
    { id: 'y1', t: 'Flat', d: 'The pale Blocks of the Plan lie on the ground, nothing stands on them.', v3: { at: 'centre', from: [-900, -560, 400], to: [0, -60], f: 1, beyond: 'blocks' }, o: B1 },
    { id: 'y2', t: 'Plain grey buildings', d: 'Boxes without roofs or windows. They get paler with distance.', v3: { at: 'centre', from: [-900, -560, 400], to: [0, -60], f: 1, beyond: 'boxes' }, o: B1 },
    { id: 'y3', t: 'Cut off', d: 'The Borough ends like a model on a table.', v3: { at: 'centre', from: [-900, -560, 400], to: [0, -60], f: 1, beyond: 'cut' }, o: { ...B1, beyond: null } }] },
  seventh: { name: '12 The seventh example', m: 2300, v: [2, 4, 6, 8].map(n => ({ id: 's' + n, seed: n - 1, t: 'Seed ' + n, d: '130 Pre-industrial, 900 Gründerzeit, 1,300 Contemporary.', o: { river: river(R1), rail: rail(T1), pull: .35, phases: big() } })) } });
root.TABS.chosen.v = [
  { id: 'example 7', seed: 3, t: 'Town of 2,330 with a river and a railway', d: 'Seed 4: 130 Pre-industrial, 900 Gründerzeit, 1,300 Contemporary.', o: root.EXAMPLES.example7 },
  { id: 'example 5', t: 'Borough of 1,072 with both', d: 'Seed 1: a village of 22, 700 Gründerzeit, 350 Contemporary.', o: B1 },
  { id: 'small', seed: 3, t: 'The same town before its last Phase', d: 'A small town: green strip, railway on the ground.', o: { river: river(R1), rail: rail(T1), pull: .35, phases: big().slice(0, 2) } },
  { id: 'from above', t: 'The Borough in 3D', d: 'Plain boxes. Roofs and facades are decided elsewhere.', v3: { at: 'centre', from: [-900, -560, 400], to: [0, -60], f: 1, beyond: 'boxes' }, o: B1 }];
root.REFS = { nienburg: ['Nienburg on the Weser', 'The river is 79 m wide. The old centre keeps back from it.'], rinteln: ['Rinteln on the Weser', 'One bridge. The far bank is built along the bridge road first.'], luckenwalde: ['Luckenwalde', 'Old centre bottom right, railway on the left, a grid of streets between them.'], wurzen: ['Wurzen', 'The station lies below the town, with a street straight to it.'], moabit: ['Berlin, Moabit', 'Quay streets with trees along the Spree, railway at the top.'] };
if (typeof module !== 'undefined') module.exports = root.EXAMPLES;
})(typeof window !== 'undefined' ? window : globalThis);
