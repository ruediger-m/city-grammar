// PROTOTYPE. The variants on each tab, for the page and for tools/check.cjs
const flat = { kind: 'flats' }, city = { kind: 'city', blockL: 98, blockD: 66, vary: .8, garden: 0, gap: 13, gapP: .3, cornerGap: .25, jog: 0, inner: 0, st: [4, 6], street: 15, wide: 21, axis: true };
const loops = { kind: 'village', siteW: 330, siteH: 310, blockL: 125, flats: 2 };
const TABS = {
  flats: { name: '1 Apartment area: buildings', refs: ['freiham', 'loretto'], v: [
    { id: 'A', t: 'Open edge', d: 'Buildings stand along the streets, with gaps of 8 to 16 m between short rows. Large Blocks get a freestanding building in the middle.', o: { ...flat, place: 'edge' } },
    { id: 'B', t: 'From closed to open', d: 'Built edges at the busy road in the north, parallel rows in the middle, freestanding buildings at the park in the south.', o: { ...flat, place: 'bands' } },
    { id: 'C', t: 'Every Block differs', d: 'Each Block draws its pattern: open edge, freestanding along the streets, or parallel rows. At the park always freestanding.', o: { ...flat, place: 'calm', mix: [[.5, 'edge'], [.3, 'loose'], [.2, 'bars']] } },
    { id: 'D', t: 'Freestanding, staggered', d: 'Only freestanding buildings, in rows that are shifted against each other.', o: { ...flat, place: 'points' } },
    { id: 'E', t: 'Parallel rows', d: 'All buildings in rows with their ends to the street.', o: { ...flat, place: 'bars' } }] },
  streets: { name: '2 Apartment area: streets', refs: ['freiham', 'loretto'], pick: true, v: [
    { id: 'F', t: 'Site cut in two, again and again', d: 'Each cut is a street. The first ones are wider. Many streets end at another one.', o: { ...flat } },
    { id: 'G', t: 'As F, with a green axis', d: 'The first cut is a 40 m wide green strip that leads to the park.', o: { ...flat, axis: true } },
    { id: 'H', t: 'As G, last cuts are footpaths', d: 'Fewer streets. Two Blocks share a green footpath between them.', o: { ...flat, axis: true, paths: true } },
    { id: 'I', t: 'Regular grid', d: 'The same cuts without any irregularity.', o: { ...flat, axis: true, vary: 0 } }] },
  village: { name: '3 Village edge', refs: ['karlsdorf'], at: 2, v: [
    { id: 'K', t: 'One loop', d: 'A single loop street with houses on both sides, the usual size for a village: under 2 ha.', o: { kind: 'village' } },
    { id: 'L', t: 'Loop with cross streets', d: 'The same loop around a larger area. Inside it, rows of two Lots back to back.', o: { ...loops } },
    { id: 'M', t: 'Dead ends', d: 'Short streets into the field, each with a turning circle of 22 m.', o: { ...loops, net: 'ends', siteH: 165 } },
    { id: 'N', t: 'As L, gardens to the south', d: 'Houses stand at the north end of their Lot, so some are close to the street and some far back.', o: { ...loops, sun: true } },
    { id: 'O', t: 'As L, denser mix', d: 'Half the houses are semi-detached or in short terraces, and Lots are smaller.', o: { ...loops, lotW: 16.5, lotD: 25, pairs: .35, rows: .15, flats: 3 } }] },
  city: { name: '4 Inner city', refs: ['bahnstadt'], at: 2, v: [
    { id: 'P', t: 'Closed edge with a few gaps', d: 'Large Blocks, built all around, broken by a few gaps.', o: { ...city, place: 'edge' } },
    { id: 'Q', t: 'One side open', d: 'Each Block is a U that opens to a street, or to the park where there is one.', o: { ...city, place: 'U' } },
    { id: 'R', t: 'Every Block differs', d: 'Each Block draws: nearly closed, one side open, or two angles with open corners.', o: { ...city, place: 'mix', mix: [[.4, 'closed'], [.35, 'U'], [.25, 'angles']] } }] } };
// the owner's choices, and the same with corrections for what still looked wrong
const pickV = (t, id) => TABS[t].v.find(z => z.id === id).o, chosen = { flats: { ...pickV('streets', 'G'), ...pickV('flats', 'C') }, village: pickV('village', 'L'), city: pickV('city', 'R') };
TABS.chosen = { name: '5 Chosen', refs: ['freiham', 'karlsdorf', 'bahnstadt'], side: true, v: [
  { id: 'C + G', t: 'Apartment area', d: 'As you chose it.', o: chosen.flats }, { id: 'L', t: 'Village edge', d: 'As you chose it.', o: chosen.village }, { id: 'R', t: 'Inner city', d: 'As you chose it.', o: chosen.city },
  { id: 'C + G corrected', t: '', d: 'More streets end at another street, so fewer run straight through.', o: { ...chosen.flats, tee: 1 } },
  { id: 'L corrected', t: '', d: 'The outer streets and the edge to the fields have a bend.', o: { ...chosen.village, kink: 16 } },
  { id: 'R corrected', t: '', d: 'The green axis runs at an angle, which makes slanted Blocks. Short separate buildings stand at the park. Some streets end at another one.', o: { ...chosen.city, tee: 1, slant: .3, parkShort: 1 } }] };
if (typeof module !== 'undefined') module.exports = TABS;
