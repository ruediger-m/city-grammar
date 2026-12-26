// Checks many seeds of every variant: node tools/check.cjs 1 20 [ids, e.g. DEF]
const G = require('../generator.js'), V = require('../variants.js'), [, , A, Z, ids] = process.argv, sum = r => r.reduce((t, p) => t + Math.abs(G.area(p)), 0), fmt = a => { a.sort((x, y) => x - y); return `${a[0]}-${a[a.length >> 1]}-${a[a.length - 1]}`; };
delete V.chosen; for (const T of Object.values(V)) for (const v of T.v) {
  if (ids && !ids.includes(v.id)) continue; const c = { overlap: 0, road: 0, yard: 0, offLot: 0, noStreet: 0, lotOverlap: 0, church: 0, hall: 0, crash: 0 }, main = [], farms = [], ha = [], built = [], empty = []; let worst = [];
  for (let s = +A; s <= +Z; s++) { let p; try { p = G.generate({ ...v.o, seed: s }); } catch (e) { c.crash++; worst.push(s + ':' + e.message); continue; }
    main.push(p.stats.main); farms.push(p.stats.farms); ha.push(+p.stats.ha.toFixed(1)); built.push(Math.round(p.stats.cover * 100)); empty.push(p.empty);
    const bb = p.buildings.map(b => { const x = b.r[0].map(q => q[0]), y = b.r[0].map(q => q[1]); return [Math.min(...x), Math.max(...x), Math.min(...y), Math.max(...y)]; }), hit = (a, b) => a[0] < b[1] && b[0] < a[1] && a[2] < b[3] && b[2] < a[3], bad = {};
    p.buildings.forEach((b, i) => { for (let j = i + 1; j < p.buildings.length; j++) if (hit(bb[i], bb[j]) && sum(G.and(b.r, p.buildings[j].r)) > 1) { c.overlap++; bad.overlap = 1; }
      const hall = b.k === 'public' && !b.church; if (!hall && sum(G.and(b.r, p.road)) > 1) { c.road++; bad.road = 1; } if (!b.church && b.lot && p.yards.some(y => sum(G.and(b.r, [y.p])) > 1)) { c.yard++; bad.yard = 1; }
      if (b.lot) { const l = p.lots.find(l => l.id === b.lot); if (sum(G.minus(b.r, [l.p])) > 1) { c.offLot++; bad.offLot = 1; } } });
    const wide = G.grow(p.road, .6); for (const l of p.lots) if (sum(G.and([l.p], wide)) < 1.2) { c.noStreet++; bad.noStreet = 1; } c.lotOverlap += Math.max(0, p.lots.reduce((t, l) => t + Math.abs(G.area(l.p)), 0) - sum(G.or(p.lots.map(l => l.p))));
    if (!p.buildings.some(b => b.church)) { c.church++; bad.church = 1; } if (v.o.town && !p.buildings.some(b => b.k === 'public' && !b.church)) { c.hall++; bad.hall = 1; } if (Object.keys(bad).length) worst.push(s + ':' + Object.keys(bad)); }
  c.lotOverlap = Math.round(c.lotOverlap); console.log(v.id, 'main', fmt(main), 'farms', fmt(farms), 'ha', fmt(ha), 'built%', fmt(built), 'empty Lots', fmt(empty), '|', Object.entries(c).filter(x => x[1]).map(x => x.join(' ')).join(', ') || 'clean', '|', worst.slice(0, 6).join(' '));
}
