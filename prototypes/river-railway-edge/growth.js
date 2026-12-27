// PROTOTYPE, throwaway. A mixed Settlement: Growth in Phases around the three Era generators, all in metres.
(function (root) {
const node = typeof module !== 'undefined', P = root.CityPre || require('./pre-industrial.js'), G = root.CityGru || require('./gruenderzeit.js'), N = root.CityCon || require('./contemporary.js'), OB = root.CityObs || require('./obstacles.js');
const V0 = root.VARIANTS || require('./values.js');
const { and, or, minus, grow, inside, near, area, rnd, C, toC, fromC, K } = P;
// ---------- helpers ----------
const add = (a, b, k = 1) => [a[0] + b[0] * k, a[1] + b[1] * k], sub = (a, b) => [a[0] - b[0], a[1] - b[1]], dot = (a, b) => a[0] * b[0] + a[1] * b[1], cross = (a, b) => a[0] * b[1] - a[1] * b[0], len = a => Math.hypot(a[0], a[1]);
const unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; }, left = a => [-a[1], a[0]], neg = a => [-a[0], -a[1]], mix = (a, b, t) => add(a, sub(b, a), t), ang = a => Math.atan2(a[1], a[0]), dirOf = t => [Math.cos(t), Math.sin(t)], TAU = Math.PI * 2, norm = t => ((t % TAU) + TAU) % TAU, clamp = (x, a, b) => Math.max(a, Math.min(b, x));
const sum = ps => ps.reduce((t, p) => t + area(p), 0), centre = p => G.centre(p), sides = p => N.sides(p), distTo = (q, ring) => Math.min(...ring.map((a, i) => len(sub(near(q, a, ring[(i + 1) % ring.length]), q))));
function offset(polys, d) { const o = new C.ClipperOffset(2.2, 100), out = new C.Paths(); o.AddPaths(polys.map(toC), C.JoinType.jtMiter, C.EndType.etClosedPolygon); o.Execute(out, d * K); return out.map(fromC); }
function simple(p, tol) { // Douglas-Peucker on a closed ring
  if (p.length < 4) return p; let a = 0, b = 0, m = 0; p.forEach((q, i) => { const d = len(sub(q, p[0])); if (d > m) { m = d; b = i; } });
  const run = (i, j) => { let k = -1, d = tol; for (let x = i + 1; x < j; x++) { const e = len(sub(near(p[x % p.length], p[i % p.length], p[j % p.length]), p[x % p.length])); if (e > d) { d = e; k = x; } } return k < 0 ? [p[i % p.length]] : [...run(i, k), ...run(k, j)]; };
  return [...run(a, b), ...run(b, p.length)];
}
const strip = (a, b, w, more = 0) => { const u = unit(sub(b, a)), n = left(u), A = add(a, u, -more), B = add(b, u, more); return [add(A, n, -w / 2), add(B, n, -w / 2), add(B, n, w / 2), add(A, n, w / 2)]; };
const disc = (c, r, n = 16) => Array.from({ length: n }, (_, i) => add(c, dirOf(i * TAU / n), r));
const lineBody = (p, w) => p.flatMap((a, i) => i ? [strip(p[i - 1], a, w), disc(a, w / 2)] : [disc(a, w / 2)]);
const wayBody = (S, p, w) => S.obst.length ? OB.band(p, w / 2) : lineBody(p, w);
const rayOut = (c, d, ring) => { let m = 0; ring.forEach((a, i) => { const b = ring[(i + 1) % ring.length], e = sub(b, a), den = cross(d, e); if (Math.abs(den) < 1e-9) return; const t = cross(sub(a, c), e) / den, s = cross(sub(a, c), d) / den; if (s >= 0 && s <= 1 && t > m) m = t; }); return m; };
const rayFirst = (c, d, ring) => { let m = 1e9; ring.forEach((a, i) => { const b = ring[(i + 1) % ring.length], e = sub(b, a), den = cross(d, e); if (Math.abs(den) < 1e-9) return; const t = cross(sub(a, c), e) / den, s = cross(sub(a, c), d) / den; if (s >= 0 && s <= 1 && t > .5 && t < m) m = t; }); return m < 1e9 ? m : 0; };
const box = (c, u, x0, x1, y0, y1) => { const n = left(u); return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]].map(([x, y]) => add(add(c, u, x), n, y)); };
const pickBy = (x, list) => { for (const [p, v] of list) { if (x < p) return v; x -= p; } return list[list.length - 1][1]; };

// ---------- values: how dense each District Kind is, for the size of the outline ----------
const KINDS = {
  tenements: { era: 'g', front: 4.26, gross: 13.5, street: 15, o: { rear: 'pairs', uneven: true, blockL: 140, blockD: 84 }, need: { square: 250, church: 600, school: 300, park: 1000, market: 1000 } },
  rows: { era: 'g', front: 10.1, gross: 33, street: 15, o: { lotW: 8, cornerW: 1.6, garden: 3, blockL: 165, blockD: 80, wingW: 3.8, wingL: 10, wingVary: .5, rear: 'back2back', wide: 20 }, need: { square: 600, church: 1000, school: 700, park: 1000 } },
  villas: { era: 'g', net: 11.9, gross: 8, street: 13, o: { kind: 'villa', rear: 'none', lotW: 20, cornerW: 1.3, garden: 7.5, blockL: 200, blockD: 90, street: 13 }, need: { square: 300, church: 800, school: 600, park: 1000 } },
  apartments: { era: 'c', front: 2.81, gross: 9.5, street: 15, o: { place: 'calm', mix: [[.5, 'edge'], [.3, 'loose'], [.2, 'bars']], tee: 1 }, need: { square: 300, school: 300, kindergarten: 150 } },
  inner_city: { era: 'c', front: 3.62, gross: 13, street: 15, o: { blockL: 98, blockD: 66, vary: .8, garden: 0, gap: 13, gapP: .3, cornerGap: .25, jog: 0, inner: 0, place: 'mix', mix: [[.4, 'closed'], [.35, 'U'], [.25, 'angles']], tee: 1, slant: .3, parkShort: 1 }, need: { square: 300, school: 300, kindergarten: 150 } },
  village_edge: { era: 'v', front: 6.1, gross: 14, street: 8, o: { blockL: 125, flats: 1 }, need: { play: 90, kinder: 200 } },
};
const RANKS = ['village', 'small town', 'middle-sized town', 'big city'], LIMITS = [500, 2000, 10000];
const rankOf = n => LIMITS.filter(l => n > l).length;
// storeys by District Kind and Rank: [lowest, highest]
const STOREYS = { village: [[1, 2], [1, 2], [2, 2], [2, 3]], town: [[2, 2], [2, 3], [2, 3], [3, 4]], tenements: [[2, 2], [2, 3], [3, 4], [4, 5]], rows: [[2, 2], [2, 2], [2, 3], [3, 3]], villas: [[2, 2], [2, 2], [2, 2], [2, 3]], apartments: [[2, 3], [3, 3], [3, 4], [4, 5]], inner_city: [[3, 3], [3, 4], [4, 5], [4, 6]], village_edge: [[1, 2], [1, 2], [2, 2], [2, 2]] };

// ---------- the first Phase: a village or an old town centre ----------
function firstPhase(S, ph) {
  const o = { ...V0[ph.form], target: ph.target * (S.o.river && S.o.river.bite ? 1 + S.o.river.bite * .55 : 1), seed: S.o.seed }, plan = P.generate(o); S.center = plan.centre || [0, 0]; placeLines(S, plan, !!o.town); if (S.obst.length) cutBack(S, plan); const rank = ph.rank !== undefined ? ph.rank : rankOf(ph.target), town = !!o.town, st = STOREYS[town ? 'town' : 'village'][rank];
  plan.buildings.forEach((b, i) => S.buildings.push({ r: b.r, k: b.k, l: b.k === 'front' ? st[0] + Math.floor(rnd(S.o.seed, 'l', i) * (st[1] - st[0] + 1)) : b.k === 'public' ? (b.church ? 4 : 2) : 1, main: !!b.main, phase: 0, kind: town ? 'town' : 'village', church: b.church, lot: b.lot }));
  S.old = plan; S.center = plan.centre || [0, 0]; S.trees.push(...plan.trees); S.walls.push(...plan.walls); S.water.push(...plan.water);
  const big = plan.outline.slice().sort((a, b) => area(b) - area(a))[0], tol = town ? 8 : 13, cl = town ? 45 : 60; let O = simple(grow(grow([big], cl), -cl + tol).sort((a, b) => area(b) - area(a))[0], tol);
  if (S.obst.length) O = simple(minus([O], S.bad).sort((a, b) => area(b) - area(a))[0], 2);
  S.O = O; S.first = O; S.oldRoad = or(plan.streets.filter(s => !s.out).flatMap(s => P.body(s)).concat(plan.squares.map(q => q.p))); if (S.obst.length) S.oldRoad = minus(S.oldRoad, S.bad);
  const made = S.buildings.filter(b => b.main).length;
  S.phases.push({ ...ph, era: 'Pre-industrial', kinds: [{ kind: town ? 'old town centre' : 'village', n: made }], rank, asked: ph.target, made, total: made, ha: area(O) / 1e4, amen: town ? ['church', 'market square', 'town hall'] : plan.greenLine ? ['church', 'green'] : ['church'], town });
  // roads that leave the place: the Main Streets of everything that comes later
  const roads = plan.streets.filter(s => s.out).map(s => ({ q: s.p[0], d: unit(sub(s.p[Math.min(3, s.p.length - 1)], s.p[0])), lane: s.id.startsWith('fl') }));
  if (S.obst.length) for (const r of roads) for (let k = 0; k < 60 && S.bad.some(b => inside(b, r.q) || distTo(r.q, b) < 6); k++) { r.d = unit(sub(r.q, S.center)); r.q = add(r.q, r.d, -4); }
  S.mains = roads.filter(r => !r.lane).map(r => newMain(S, r.q, r.d)); S.snaps = [];
  for (const r of roads) if (r.lane) S.snaps.push(...reachBorder(S, r.q, r.d, 7));
  // dead ends of lanes near the edge can run on, if no Lot is in the way
  plan.streets.forEach(s => { if (s.out || s.id === 'ring' || s.id === 'rl') return; const e = s.p[s.p.length - 1], d = unit(sub(e, s.p[s.p.length - 2])); if (plan.streets.some(z => z !== s && z.p.some((a, i) => i && len(sub(near(e, z.p[i - 1], a), e)) < 6))) return; S.snaps.push(...reachBorder(S, e, d, 7, true)); });
  S.mains.sort((a, b) => norm(ang(sub(a.q, S.center))) - norm(ang(sub(b.q, S.center))));
}
// where the river and the railway run: their place is given as an angle seen from the Centre and a distance, or follows from the old roads
function placeLines(S, plan, town) {
  const c = S.center, big = plan.outline.slice().sort((a, b) => area(b) - area(a))[0], ext = n => Math.max(...big.map(p => dot(sub(p, c), n))), roads = plan.streets.filter(s => s.out && !s.id.startsWith('fl')).map(s => unit(sub(s.p[0], c))), r0 = Math.sqrt(area(big) / Math.PI);
  const R = S.o.river, T = S.o.rail; S.obst = [];
  if (R) { const road = roads[(R.road ?? Math.floor(rnd(S.o.seed, 'rr') * roads.length)) % roads.length], a = R.angle ?? ang(road) + (rnd(S.o.seed, 'ra') - .5) * .5, strip = R.strip ?? 16, dist = R.dist ?? ext(dirOf(a)) * (1 - (R.bite ?? .2)) + R.w / 2 + strip; S.obst.push(OB.make(S, 'river', { bend: 38, pen: 260, every: 420, strip, bank: 'green', street: 0, ...R, angle: a, dist })); }
  if (T) { let a = T.angle; if (a === undefined) { const from = S.obst[0] ? S.obst[0].v.angle + Math.PI : rnd(S.o.seed, 'ta') * TAU; let best = null; for (let i = -6; i <= 6; i++) { const t = from + i * .13, m = Math.min(...roads.map(r => Math.abs(norm(ang(r) - t + Math.PI) - Math.PI))); const v = Math.min(m, .55) - Math.abs(i) * .02; if (!best || v > best.v) best = { v, t }; } a = best.t; } S.obst.push(OB.make(S, 'rail', { w: 12, bend: 26, pen: 150, every: 260, strip: 8, bank: 'backs', street: 0, dist: 430, ...T, angle: a })); }
  for (const o of S.obst) o.street = o.v.street || 0; S.zones = OB.zones(S); S.wet = S.obst.flatMap(o => o.body); S.wetPlus = offset(S.wet, 3.2); S.cross = [];
}
function cutBack(S, plan) { // no Lot or building of the old place may lie on the river or beyond it
  const bad = or([...S.wet, ...S.zones.filter(z => z.pen > 0).flatMap(z => z.polys)]), hit = p => and([p], bad).reduce((t, q) => t + Math.abs(area(q)), 0) > 1, gone = new Set(plan.lots.filter(l => hit(l.p)).map(l => l.id)); S.bad = bad;
  plan.lots = plan.lots.filter(l => !gone.has(l.id)); plan.buildings = plan.buildings.filter(b => !gone.has(b.lot) && !hit(b.r[0])); plan.trees = plan.trees.filter(t => !bad.some(b => inside(b, t))); plan.walls = plan.walls.filter(w => !w.some(q => bad.some(b => inside(b, q)))); plan.yards = plan.yards.filter(y => !hit(y.p) || y.town || plan.greenLine);
}
function newMain(S, q, d) { const c = S.center, t = rayFirst(q, d, S.O), e = add(q, d, t); return { p: [q, e], q: e, d: unit(add(d, unit(sub(e, c)))), w: S.mainW, from: q }; }
function reachBorder(S, q, d, w, check) { const t = rayFirst(q, d, S.O); if (!(t > 0 && t < 110)) return []; const e = add(q, d, t); if (check && S.old.lots.some(l => and([strip(q, e, w - 1, -1)], [l.p]).reduce((s, p) => s + Math.abs(area(p)), 0) > 4)) return []; return [{ q: e, d, w, from: q }]; }

// ---------- Growth of a later Phase ----------
const wayOf = (S, m) => [...m.p, ...(m.rest && m.rest.length ? m.rest : [add(m.p[m.p.length - 1], m.d, 4000)])];
const cutWay = (S, p, R) => { const c = S.center, pts = [p[0]]; for (let i = 1; i < p.length; i++) { if (i > 1 && len(sub(p[i], c)) >= R) { const a = p[i - 1], b = p[i]; let lo = 0, hi = 1; for (let k = 0; k <= 60; k++) if (len(sub(mix(a, b, k / 60), c)) >= R) { hi = k / 60; lo = Math.max(0, (k - 1) / 60); break; } for (let k = 0; k < 20; k++) { const t = (lo + hi) / 2; len(sub(mix(a, b, t), c)) < R ? lo = t : hi = t; } if (hi > 1e-4) pts.push(mix(a, b, hi)); return pts; } pts.push(p[i]); } return pts; };
const atR = (S, m, R) => cutWay(S, wayOf(S, m), R); // the Main Street from the old edge out to distance R from the Centre
const penAt = (S, q) => { const z = S.zones.find(z => z.polys.some(p => inside(p, q))); return z ? z.pen : null; };
function mainEnd(S, m, R, noFar) { // how far a Main Street is built: land behind an obstacle counts as further away
  const p = wayOf(S, m), out = [p[0]], built = m.built || 1; if (!S.obst.length) return atR(S, m, R); let bank = null; // bank: the last point before a crossing
  for (let i = 1; i < p.length; i++) { const L = len(sub(p[i], p[i - 1])), n = Math.max(1, Math.ceil(L / 6)); for (let k = 1; k <= n; k++) { const q = mix(p[i - 1], p[i], k / n), z = penAt(S, q); if (i <= built && i === 1) continue; if (z === null) { if (!bank) bank = { pts: [...out, mix(p[i - 1], p[i], (k - 1) / n)] }; continue; } if (z > 0 && bank && !bank.far) bank.far = q; if (z > 0 && noFar && bank && i > built) return bank.pts; if (len(sub(q, S.center)) >= R - z) { if (z > 0 && bank && len(sub(q, bank.far)) < 60 && i > built) return bank.pts; return [...out, q]; } } out.push(p[i]); } return out;
}
function wedge(S, k, R, ph, part, ks) { // the land between two Main Streets out to R; part = share of the angle that is used
  const M = S.mains, A = M[k], B = M[(k + 1) % M.length], c = S.center, f = ph.grow === 'along' ? [1 + (S.o.soft ?? .07), 1 - (S.o.soft ?? .07)] : [1, 1], j = (...x) => 1 + (rnd(S.o.seed, 'edge', S.phases.length, k, ...x) - .5) * 1.6 * S.o.ragged;
  const pull = d => S.station && S.o.pull ? 1 + S.o.pull * Math.max(0, dot(d, S.station.dir)) ** 3 : 1, jm = i => 1 + (rnd(S.o.seed, 'edgeM', S.phases.length, i) - .5) * 2 * S.o.ragged, tp = S.o.taper ?? .6, free = (own, other) => !!(ks && !part && tp < 1 && !ks.includes(other)), eA = free(k, (k + M.length - 1) % M.length), eB = free(k, (k + 1) % M.length),
    old = m => rayOut(c, unit(sub(m.q, c)), S.O), end = (m, i, e) => { const r = R * f[0] * jm(i) * pull(unit(sub(m.q, c))), o = old(m); return e && r > o ? o + (r - o) * tp : r; }, a = atR(S, A, end(A, k, eA)), b = atR(S, B, end(B, (k + 1) % M.length, eB)), a0 = ang(sub(a[a.length - 1], c)), span0 = norm(ang(sub(b[b.length - 1], c)) - a0) || TAU, shut = S.obst.length && (len(sub(a[a.length - 1], b[b.length - 1])) < 3 || (M.length > 2 && span0 > 4.5)), span = shut ? 0 : span0 * (part || 1), n = Math.max(eA || eB ? 2 : 0, ph.grow === 'along' ? (span > 1 ? 2 : 1) : 0, Math.round(span * R / 330) - (part ? 0 : 1)), pts = [];
  for (let i = 1; i <= (shut ? 0 : n); i++) { const t = part ? i / n : i / (n + 1), far = part && i === n ? 1 : ph.grow === 'along' ? f[1] + (f[0] - f[1]) * Math.abs(2 * t - 1) ** 2 : 1; const dir = dirOf(a0 + span * t), o = rayOut(c, dir, S.O), g = Math.min(eA ? tp + (1 - tp) * Math.min(1, t * 1.8) : 1, eB ? tp + (1 - tp) * Math.min(1, (1 - t) * 1.8) : 1), r = R * far * j(i) * pull(dir); pts.push(add(c, dir, r > o ? o + (r - o) * g : r)); }
  return { ring: [c, ...a, ...pts, ...(part ? [] : b.reverse())], a, b, k, part, a0, span, ra: end(A, k, eA), rb: end(B, (k + 1) % M.length, eB) };
}
function region(S, ks, R, ph, part) {
  if (!S.obst.length) return ks.map(k => wedge(S, k, R, ph, part, ks)).map(w => ({ w, polys: minus([w.ring], [S.O]) }));
  return ks.map(k => { const w = wedge(S, k, R, ph, part, ks), polys = []; for (const z of S.zones) { const r = R - z.pen; if (r < 60) continue; const ring = z.pen ? wedge(S, k, r, ph, part, ks).ring : w.ring; let L = minus(and([ring], z.polys), [S.O]); if (z.pen) { L = L.filter(p => reach(S, p, k)); w.far = w.far || L.length > 0; } else L = L.filter(p => area(p) > 0); polys.push(...L); } return { w, polys }; });
}
// land behind the river or the railway counts only if a crossing leads there and it is deep enough for Blocks
function reach(S, p, k) { if (area(p) < 5000) return false; const M = S.mains, t = S.cross.filter(c => { const e = add(c.q, c.n, c.o.half + 8), f = add(c.q, c.n, -c.o.half - 8); return distTo(e, p) < 40 || distTo(f, p) < 40; }); if (!t.length && !and([p], [offset([S.O], 20)[0]]).length) return false; const c = (t[0] || {}).o || S.obst[0], u = c.t, r = G.range(p, u); return area(p) / (r[1] - r[0]) > 62; }
const aim = (S, m) => { let b = null; for (const o of S.obst) for (const p of o.body) { const t = OB.rayFirst(m.p[m.p.length - 1], m.d, p); if (t < 3600 && (!b || t < b.t)) b = { t, o }; } if (!b) return 2; const X = add(m.p[m.p.length - 1], m.d, b.t); return Math.abs(cross(m.d, OB.nearest(X, b.o.line).u)); };
function routeAll(S) { if (!S.obst.length || S.routed) return; S.routed = true; // the ways are fixed once, a later Phase only follows them
  const drop = new Set(); for (const m of S.mains.slice().sort((a, b) => (a.via ? 1 : 0) - (b.via ? 1 : 0) || aim(S, b) - aim(S, a))) if (!OB.route(S, m)) { drop.add(m); S.lost.push({ p: [...m.p.slice(-1), ...m.rest], w: 12 }); m.runs = null; } S.mains = S.mains.filter(m => !drop.has(m)); }
function placeStation(S) { // on the Centre's side of the railway, where it comes nearest and no Main Street crosses close by
  const o = S.obst.find(o => o.k === 'rail'); if (!o || S.station || S.o.station === false) return; const G_ = OB.beside(o.line, o.half), at0 = OB.nearest(S.center, G_); let best = null;
  for (let x = -320; x <= 320; x += 20) { const b = OB.nearest(add(at0.m, at0.u, x), G_), near_ = Math.min(1e9, ...S.cross.filter(c => c.o === o).map(c => len(sub(c.q, b.m)))), wet = Math.min(1e9, ...S.obst.filter(z => z !== o).map(z => OB.nearest(b.m, z.line).d - z.half)), v = len(sub(b.m, S.center)) + (near_ < 150 ? 400 + 150 - near_ : 0) + (wet < 110 ? 900 : 0); if (!best || v < best.v) best = { v, b }; }
  const B = best.b.m, u = best.b.u, n = left(u), dir = unit(sub(B, S.center)), h = S.mainW / 2, [W, D] = S.o.square || [27, 52], st = S.station = { o, B, u, n, dir, fresh: true, site: box(B, u, -W, W, 0, D), house: box(B, u, -22.5, 22.5, 1.5, 15.5) };
  const q0 = S.snaps.filter(s => Math.abs(norm(ang(sub(s.q, S.center)) - ang(dir) + Math.PI) - Math.PI) < .3)[0], q = q0 ? q0.q : add(S.center, dir, rayOut(S.center, dir, S.O)); if (q0) S.snaps = S.snaps.filter(s => s !== q0);
  const F = add(B, n, D + h), others = S.cross.filter(c => c.o === o).sort((a, b) => len(sub(a.q, B)) - len(sub(b.q, B)))[0], turn = others ? (dot(sub(others.q, B), u) > 0 ? -1 : 1) : rnd(S.o.seed, 'stturn') < .5 ? 1 : -1;
  const m = { p: [q0 ? q0.from || add(q, dir, -8) : add(q, dir, -1), q], q, d: unit(sub(F, q)), w: S.mainW, from: q, station: true, rail: o, turn, via: [F, add(F, u, turn * (W + h)), add(add(B, u, turn * (W + h)), n, h)] };
  // a Main Street that already leads there gives way to the station street
  S.mains = S.mains.filter(z => { const k = Math.abs(norm(ang(sub(z.q, S.center)) - ang(sub(q, S.center)) + Math.PI) - Math.PI); if (k < .3) { S.cross = S.cross.filter(c => c.m !== z); return false; } return true; }); st.main = m; S.mains.push(m); OB.route(S, m) || S.mains.pop();
}
function prepareMains(S, est) { // no gap between two Main Streets may get too wide
  if (!S.obst.length) return prepareOpen(S, est);
  const c = S.center, A = m => norm(ang(sub(atR(S, m, Math.max(est, len(sub(m.p[m.p.length - 1], c)) + 2)).pop(), c))), no = []; S.stationNear = (o, X) => S.station && S.station.o === o && len(sub(X, S.station.B)) < 120;
  // two Main Streets that have joined are sorted by where they come from
  const inner = m => { const J = m.joined, r = J ? Math.max(len(sub(m.p[1] || m.p[0], c)) + 2, len(sub(J, c)) - 25) : 0; return r; }, order = () => { S.mains.forEach(m => m.a = A(m)); S.mains.sort((a, b) => { const d = norm(a.a - b.a + Math.PI) - Math.PI; if (Math.abs(d) > .004) return a.a - b.a; const r = Math.max(inner(a), inner(b)) || est, x = ang(sub(atR(S, a, r).pop(), c)), y = ang(sub(atR(S, b, r).pop(), c)); return norm(x - y + Math.PI) - Math.PI; }); };
  for (let guard = 0; guard < 14; guard++) {
    order(); const M = S.mains; let worst = null;
    M.forEach((m, i) => { const n = M[(i + 1) % M.length], g = M.length === 1 ? TAU : norm(n.a - m.a), t = m.a + g / 2; if (no.some(x => Math.abs(norm(x - t + Math.PI) - Math.PI) < .12)) return; if (!worst || g > worst.g) worst = { g, i, t }; });
    if (!worst || (worst.g < 2.0 && worst.g * est < 760)) break; const m = M[worst.i], m2 = M[(worst.i + 1) % M.length], t = worst.t, dir = dirOf(t), edge = rayOut(c, dir, S.O), wet = Math.min(...S.obst.flatMap(o => o.body.map(b => OB.rayFirst(c, dir, b)))), far = wet < est;
    const done = z => { if (OB.route(S, z)) { M.push(z); return true; } S.cross = S.cross.filter(c => c.m !== z); no.push(t); return false; };
    if (far) { // the land there lies behind an obstacle: a fork behind the crossing, if one of the two neighbours has one
      const o = S.obst.map(o => ({ o, t: Math.min(...o.body.map(b => OB.rayFirst(c, dir, b))) })).sort((a, b) => a.t - b.t)[0], b = [m, m2].find(z => S.cross.some(c => c.m === z && c.o === o.o)); if (est - o.o.pen < o.t + 2 * o.o.half + 90) { no.push(t); continue; }
      if (b) { const x = S.cross.find(c => c.m === b && c.o === o.o), way = wayOf(S, b), k = way.findIndex((q, i) => i && len(sub(near(x.q, way[i - 1], q), x.q)) < 2); if (k < 0) { no.push(t); continue; } const E = way[k] || way[way.length - 1], nx = way[k + 1] || add(E, b.d, 500), L = 30 + 50 * rnd(S.o.seed, 'forkAt', M.length), F = add(E, unit(sub(nx, E)), Math.min(L, len(sub(nx, E)) * .9)); const T = add(c, dir, Math.max(est, len(sub(F, c)) + 180)), stem = [...way.slice(0, k + 1), F], rest = [...way.slice(k + 1)];
        const z = { p: stem.slice(), q: add(c, dir, len(sub(b.q, c))), d: unit(sub(T, F)), w: S.mainW, fork: F, from: F }; if (done(z)) { b.p = stem; b.rest = rest; b.d = unit(sub(nx, E)); S.forks.push(F); } continue; }
      if (wet - edge < 70) { no.push(t); continue; } }
    const near_ = S.snaps.filter(s => { const d = Math.abs(norm(ang(sub(s.q, c)) - t + Math.PI) - Math.PI); return d < worst.g * .24; }).sort((a, b) => Math.abs(norm(ang(sub(a.q, c)) - t + Math.PI) - Math.PI) - Math.abs(norm(ang(sub(b.q, c)) - t + Math.PI) - Math.PI))[0];
    if (near_) { const z = newMain(S, near_.from || add(near_.q, near_.d, -8), near_.d); z.q = near_.q; z.p = [near_.from || near_.q, near_.q]; S.snaps = S.snaps.filter(s => s !== near_); done(z); continue; }
    if (wet - edge < 70) { no.push(t); continue; } const q = add(c, dir, edge); done({ p: [add(q, dir, -1), q], q, d: dir, w: S.mainW, from: q });
  }
  order();
}
function prepareOpen(S, est) {
  const c = S.center, A = m => norm(ang(sub(m.q, c)));
  for (let guard = 0; guard < 8; guard++) {
    S.mains.sort((a, b) => A(a) - A(b)); const M = S.mains; let worst = null;
    M.forEach((m, i) => { const n = M[(i + 1) % M.length], g = M.length === 1 ? TAU : norm(A(n) - A(m)); if (!worst || g > worst.g) worst = { g, i }; });
    if (!M.length || (worst.g < 2.0 && worst.g * est < 760)) break; const m = M[worst.i], t = A(m) + worst.g / 2;
    // first choice: an old lane that ends at the edge there; else a fork; else a new road
    const near_ = S.snaps.filter(s => { const d = Math.abs(norm(ang(sub(s.q, c)) - t + Math.PI) - Math.PI); return d < worst.g * .24; }).sort((a, b) => Math.abs(norm(ang(sub(a.q, c)) - t + Math.PI) - Math.PI) - Math.abs(norm(ang(sub(b.q, c)) - t + Math.PI) - Math.PI))[0];
    if (near_) { const z = newMain(S, near_.from || add(near_.q, near_.d, -8), near_.d); z.q = near_.q; z.p = [near_.from || near_.q, near_.q]; M.push(z); S.snaps = S.snaps.filter(s => s !== near_); continue; }
    if (S.o.fork !== false && worst.g < 2.2) { const side = rnd(S.o.seed, 'fork', M.length) < .5, b = side ? m : M[(worst.i + 1) % M.length], F = add(b.p[b.p.length - 1], b.d, 45 + 60 * rnd(S.o.seed, 'forkAt', M.length)), T = add(c, dirOf(t), Math.max(est, len(sub(F, c)) + 180)), z = { p: [...b.p, F], q: add(c, dirOf(t), len(sub(b.q, c))), d: unit(sub(T, F)), w: S.mainW, fork: F, from: F }; b.p.push(F); M.push(z); S.forks.push(F); continue; }
    const q = add(c, dirOf(t), rayOut(c, dirOf(t), S.O)); M.push({ p: [add(q, dirOf(t), -1), q], q, d: dirOf(t), w: S.mainW, from: q });
  }
}
// cut a piece of land at its inward corners, each cut is a street, until every piece is convex
function convexCells(p, w, snaps, out, depth = 0) {
  p = simple(p, 1.2); if (p.length < 3 || area(p) < 700) return area(p) > 0 && p.length > 2 ? [{ p, scrap: 1 }] : [];
  const n = p.length; let worst = null; p.forEach((v, i) => { const a = p[(i + n - 1) % n], b = p[(i + 1) % n], u = unit(sub(v, a)), t = unit(sub(b, v)), s = cross(u, t); if (s < -.03 && (!worst || s < worst.s || dot(u, t) < 0)) worst = { i, s, u, t, a, b, v, dev: len(sub(near(v, a, b), v)) }; });
  if (!worst || depth > 14) return [{ p }]; const { v, u, t, i } = worst;
  if (worst.dev < 1.6) { const q = p.slice(); q.splice(i, 1); return convexCells(q, w, snaps, out, depth + 1); }
  // a village edge gives up a narrow strip instead of getting one more street
  if (w < 10) { const h = [left(u), left(t)].map(m => G.half(p, v, m)).filter(z => z.length > 2 && area(z) > 0).sort((a, b) => area(b) - area(a))[0]; if (h && area(p) - area(h) < 1300) return convexCells(h, w, snaps, out, depth + 1); }
  const cand = [unit(sub(u, t)), u, neg(t), unit(add(u, neg(t)))]; p.forEach((a, k) => { if (k === i || k === (i + n - 1) % n) return; cand.push(neg(left(unit(sub(p[(k + 1) % n], a))))); }); snaps.forEach(s => { if (len(sub(s.q, v)) < 26) cand.push(Object.assign(s.d.slice(), { snap: 1 })); });
  let best = null; for (const d of cand) { if (cross(u, d) < -.02 && cross(d, t) < -.02 ? false : !(cross(u, d) >= -.02 || cross(d, t) >= -.02)) continue;
    // d has to point into the piece
    if (!inside(p, add(v, d, .5))) continue; let hit = null; p.forEach((a, k) => { if (k === i || k === (i + n - 1) % n) return; const b = p[(k + 1) % n], e = sub(b, a), den = cross(d, e); if (Math.abs(den) < 1e-9) return; const x = cross(sub(a, v), e) / den, y = cross(sub(a, v), d) / den; if (y >= 0 && y <= 1 && x > .5 && (!hit || x < hit.x)) hit = { x, e: unit(e) }; }); if (!hit) continue;
    const deg = x => Math.acos(clamp(x, -1, 1)) * 57.3, h = Math.asin(Math.min(1, Math.abs(cross(d, hit.e)))) * 57.3, a1 = deg(dot(d, neg(u))), a2 = deg(dot(d, t)), end = add(v, d, hit.x), parts = minus([p], [strip(v, end, w, w * 2)]).filter(z => area(z) > 50), small = Math.min(...parts.map(area));
    const s = Math.min(h, a1, a2, 95) - (parts.length < 2 ? 200 : small < 3500 ? 50 : 0) - (parts.some(z => { const l = N.sides(z).reduce((a, b) => b.L > a.L ? b : a), r = G.range(z, l.u); return area(z) / (r[1] - r[0]) < 48; }) ? 45 : 0) + (d.snap ? 25 : 0) - Math.max(0, 180 - a1 < 0 ? 40 : 0); if (!best || s > best.s) best = { s, parts, end, d }; }
  if (!best || best.parts.length < 2) { const q = G.half(p, v, left(u)), r = G.half(p, v, left(t)), k = Math.abs(area(q)) > Math.abs(area(r)) ? q : r; return k.length > 2 && area(k) > 0 && area(k) < area(p) - 1 ? convexCells(k, w, snaps, out, depth + 1) : [{ p, scrap: 1 }]; }
  out.streets.push({ p: [v, best.end], w }); return best.parts.flatMap(q => convexCells(q, w, snaps, out, depth + 1));
}
const cutCell = (c, o, n, w, out) => { const a = G.half(c.p, add(o, n, -w / 2), neg(n)), b = G.half(c.p, add(o, n, w / 2), n), e = left(n), r = c.p.map(q => dot(sub(q, o), e)); if (a.length < 3 || b.length < 3) return null; out.streets.push({ p: [add(o, e, Math.min(...r)), add(o, e, Math.max(...r))], w, clip: c.p }); return [{ ...c, p: G.clean(a, .5) }, { ...c, p: G.clean(b, .5) }]; };
function atShare(p, n, f) { const r = G.range(p, n), A = area(p); let lo = r[0], hi = r[1]; for (let k = 0; k < 30; k++) { const m = (lo + hi) / 2, h = G.half(p, [n[0] * m, n[1] * m], neg(n)); (h.length > 2 ? area(h) : 0) < A * f ? lo = m : hi = m; } return [n[0] * lo, n[1] * lo]; }

// which District Kind each piece of land gets
function assign(S, cells, ph, out) {
  const kinds = Object.entries(ph.kinds), tot = kinds.reduce((t, [k, s]) => t + s / KINDS[k].gross, 0), share = kinds.map(([k, s]) => [k, s / KINDS[k].gross / tot]), A = cells.reduce((t, c) => t + area(c.p), 0), c0 = S.center;
  if (kinds.length === 1) return cells.map(c => ({ ...c, kind: kinds[0][0] }));
  const w = Math.max(...kinds.map(([k]) => KINDS[k].street)) + 5, done = [];
  if (ph.split === 'bands') { // dense inside, open outside: every piece is cut at the same share of its land
    let todo = cells.slice(), left_ = 1; share.forEach(([k, s], i) => { if (i === share.length - 1) return done.push(...todo.map(c => ({ ...c, kind: k }))); const f = s / left_, next = []; for (const c of todo) { const n = unit(sub(centre(c.p), c0)), T = sides(c.p).reduce((a, b) => dot(b.n, n) > dot(a.n, n) ? b : a), z = area(c.p) > 14000 && cutCell(c, atShare(c.p, T.n, f), T.n, w, out); if (z) { done.push({ ...z[0], kind: k }); next.push(z[1]); } else (f > .5 ? done : next).push(f > .5 ? { ...c, kind: k } : c); } todo = next; left_ -= s; }); return done; }
  // whole sides: go round the Settlement and give each District Kind one stretch
  const a0 = ph.start !== undefined ? ph.start : rnd(S.o.seed, 'start', S.phases.length) * TAU, A_ = c => norm(ang(sub(centre(c.p), c0)) - a0), todo = cells.slice().sort((a, b) => A_(a) - A_(b)); let i = 0, need = share[0][1] * A;
  while (todo.length) { const c = todo.shift(), a = area(c.p); if (i === share.length - 1 || a <= need + 9000) { done.push({ ...c, kind: share[i][0] }); need -= a; if (need < 9000 && i < share.length - 1) { i++; need += share[i][1] * A; } continue; }
    const r = unit(sub(centre(c.p), c0)), n = left(r), z = need > 9000 && cutCell(c, atShare(c.p, n, need / a), n, w, out); if (z) { done.push({ ...z[0], kind: share[i][0] }); todo.unshift(z[1]); i++; need = share[i][1] * A; } else { i++; need += share[i][1] * A; todo.unshift(c); } }
  return done;
}

function laterPhase(S, ph, last) {
  const idx = S.phases.length, before = S.total, kinds = Object.entries(ph.kinds), main = kinds[0][0], era = KINDS[main].era; ph = { grow: 'along', split: 'sides', park: 'old', edge: 'rows', ...ph }; // chosen by the owner
  const gross = 1 / kinds.reduce((t, [k, s]) => t + s / KINDS[k].gross, 0), need0 = ph.target / gross * 1e4, rO = Math.sqrt(area(S.O) / Math.PI), wb = ph.border || (era === 'v' ? 9 : 16); S.mw = era === 'v' ? 12 : S.mainW;
  const est = Math.sqrt((need0 + area(S.O)) / Math.PI) * (S.obst.length ? 1.05 : .95), rankNow = ph.rank !== undefined ? ph.rank : S.o.borough ? 3 : Math.max(S.phases[0].town ? 1 : 0, rankOf(before + ph.target)); routeAll(S); S.o.square ||= rankNow >= 3 ? [45, 58] : [27, 52]; if (rankNow >= 1) placeStation(S);
  prepareMains(S, est);
  const M = S.mains, all = M.map((_, i) => i), dMin = era === 'v' ? 165 : S.o.dMin || 120, dMax = era === 'v' ? 300 : S.o.dMax || 350, areaAt = (ks, R, part) => region(S, ks, R, ph, part).reduce((t, x) => t + sum(x.polys), 0);
  const solve = (ks, A, part) => { let lo = 40, hi = 3000; for (let k = 0; k < 22; k++) { const m = (lo + hi) / 2; areaAt(ks, m, part) < A ? lo = m : hi = m; } return (lo + hi) / 2; };
  const mid = k => { const a = ang(sub(M[k].q, S.center)); return a + (norm(ang(sub(M[(k + 1) % M.length].q, S.center)) - a) || TAU) / 2; }, depthOf = (ks, R) => ks.reduce((t, k) => t + R - rayOut(S.center, dirOf(mid(k)), S.O), 0) / ks.length;
  let ks = all, part = 0, pref = ph.side !== undefined ? ph.side : rnd(S.o.seed, 'side', idx) * TAU, need = need0;
  const off = k => Math.abs(norm(mid(k) - pref + Math.PI) - Math.PI) / Math.PI * (ph.side !== undefined ? 9 : .5) + rayOut(S.center, dirOf(mid(k)), S.O) / rO + (S.obst.length && Math.min(...S.obst.flatMap(o => o.body.map(b => OB.rayFirst(S.center, dirOf(mid(k)), b)))) < rayOut(S.center, dirOf(mid(k)), S.O) + 130 ? 1.2 : 0); // the side where the edge is nearest to the Centre comes first, with some chance
  if (ph.grow === 'side' || depthOf(all, solve(all, need0)) < dMin) { // too thin all round: take as few sides as possible
    // land between a Main Street and its fork starts outside the old edge: it has to wait until a side next to it is built
    const joined = k => or([offset([S.O], 3)[0], ...region(S, [k], rayOut(S.center, dirOf(mid(k)), S.O) + 250, ph).flatMap(x => x.polys)]).filter(p => Math.abs(area(p)) > 500).length === 1, order = all.filter(joined).sort((a, b) => off(a) - off(b)); if (!order.length) order.push(...all); ks = [order[0]]; while (ks.length < M.length && depthOf(ks, solve(ks, need0)) > dMax) { const l = (ks[0] + M.length - 1) % M.length, r = (ks[ks.length - 1] + 1) % M.length; if (ks.includes(l) && ks.includes(r)) break; off(l) < off(r) || ks.includes(r) ? ks.unshift(l) : ks.push(r); }
    if (ks.length === 1) { const d = dMin * 1.5, r0 = rayOut(S.center, dirOf(mid(ks[0])), S.O) + d; if (areaAt(ks, r0) > need0 * 1.15) { let lo = .12, hi = 1; for (let i = 0; i < 18; i++) { const m = (lo + hi) / 2; areaAt(ks, r0, m) < need0 ? lo = m : hi = m; } part = hi; } }
  }
  let best = null; const tries = S.o.correct === false ? 1 : era === 'v' ? 9 : 5; // correct the outline with what the streets and Blocks leave, not with Lots
  for (let it = 0; it < tries; it++) { const R = solve(ks, need, part), t = layout(S, ph, ks, R, part, wb, idx, before), miss = t.expect / ph.target - 1; if (!best || Math.abs(miss) < Math.abs(best.miss)) best = { ...t, miss, R }; if (Math.abs(miss) < .02) break; need *= clamp(Math.pow(ph.target / t.expect, it < 3 ? 1 : .5), .6, 1.6); }
  finish(S, ph, best, ks, part, wb, idx, before, last);
}

// try the direction of every longer side and keep the one that leaves the fewest pointed Blocks; a Main Street has a small advantage
function bestAxis(T, first, run) {
  const dirs = [first, ...T.filter(s => s !== first && s.L > 60)].filter((s, i, a) => a.findIndex(z => { const k = Math.abs(dot(z.u, s.u)); return k > .995 || k < .1; }) === i); if (dirs.length < 2) return first;
  let best = null; for (const s of dirs) { const B = run(s).filter(b => b.p.length > 2); if (!B.length) continue; let bad = 0, big = 0; for (const b of B) { const q = simple(b.p, 6), n = q.length; let k = n < 4 ? 1 : 0; q.forEach((v, i) => { const c = dot(unit(sub(q[(i + n - 1) % n], v)), unit(sub(q[(i + 1) % n], v))); if (c > .64) k++; }); bad += k; if (area(b.p) > 26000) big += 2; } const v = (bad + big) / B.length + (s === first ? 0 : s.main ? .05 : .14); if (!best || v < best.v - 1e-9) best = { v, s }; } return best ? best.s : first;
}

// land on the far bank that no bridge of this Phase touches still belongs to the outline: a strip across the river ties it on
function oneRing(P_) {
  let L = P_.filter(p => area(p) > 0).sort((a, b) => area(b) - area(a)); const main = [L[0]], rest = L.slice(1).filter(p => area(p) > 600); if (!rest.length) return P_;
  for (const p of rest) { let b = null; const A = main[0]; for (const [X, Y] of [[p, A], [A, p]]) X.forEach(q => { const m = near2ring(q, Y), d = len(sub(m, q)); if (!b || d < b.d) b = { d, q, m }; }); const j = or([main[0], p, strip(b.q, b.m, 14, 9)]).filter(z => area(z) > 0).sort((a, b) => area(b) - area(a)); main[0] = j[0]; }
  return main;
}

// ---------- Streets and Blocks of one Phase, for one size of its outline ----------
function layout(S, ph, ks, R, part, wb, idx, before) {
  const out = { streets: [], cells: [], scraps: [] }, reg = region(S, ks, R, ph, part), M = S.mains;
  const mainsNow = M.map((m, k) => { const r = [k, (k + M.length - 1) % M.length].filter(x => ks.includes(x)); if (!r.length || (part && k !== ks[0])) return null; const w = reg.find(x => x.w.k === k), z = w ? w.w.a : reg.find(x => x.w.k === (k + M.length - 1) % M.length).w.b.slice().reverse(); return S.obst.length ? mainEnd(S, m, w ? w.w.ra : reg.find(x => x.w.k === (k + M.length - 1) % M.length).w.rb, !reg.some(x => x.w.far && (x.w.k === k || x.w.k === (k + M.length - 1) % M.length))) : z; });
  const streetsM = M.flatMap((m, k) => mainsNow[k] ? wayBody(S, mainsNow[k], S.mw) : wayBody(S, m.p.length > 2 ? m.p : [m.p[1], add(m.p[1], m.d, 5)], S.mw)), hard = !S.obst.length ? or([...offset([S.O], wb), ...streetsM]) : or([...S.zones.flatMap(z => and(offset(and([S.O], z.polys), wb), z.polys)), ...streetsM, ...S.wetPlus, ...(S.station ? [S.station.site] : [])]);
  // the outline: older land, the new pieces and the streets between them, but not a Main Street that has a side still open
  const flank = M.flatMap((m, k) => { const a = ks.includes(k), b = ks.includes((k + M.length - 1) % M.length); return mainsNow[k] && !(a && b) ? wayBody(S, mainsNow[k], S.mw) : []; }), landAll = or([S.O, ...reg.flatMap(x => x.polys), ...(S.obst.length ? and(or(M.flatMap((m, k) => mainsNow[k] ? lineBody(mainsNow[k], S.mw) : [])), offset(S.obst.flatMap(o => o.body), 9)) : [])]); let O2 = flank.length ? or([S.O, ...minus(landAll, flank)]) : landAll; O2 = offset(offset(O2, 9), -9); if (S.obst.length) O2 = oneRing(O2); O2 = O2.sort((a, b) => area(b) - area(a))[0]; O2 = simple(O2, .6);
  const pieces = x => S.obst.length ? offset(offset(minus(x.polys, hard), -2.5), 2.5).filter(p => area(p) > 60) : minus(x.polys, hard); // opened, so that no needles stay
  if (S.obst.length) { const took = []; for (const x of reg) { if (took.length) x.polys = minus(x.polys, took).filter(p => area(p) < 0 || area(p) > 60); took.push(...x.polys); } } // two sides never share land
  for (const x of reg) for (const p of pieces(x)) for (const c of convexCells(p, KINDS[Object.keys(ph.kinds)[0]].street, S.snaps, out)) { if (c.scrap || area(c.p) < 1500 || (() => { const l = N.longest(c.p), r = G.range(c.p, l.u); return area(c.p) / (r[1] - r[0]) < 27; })()) out.scraps.push(c.p); else out.cells.push({ p: G.clean(c.p, .8), k: x.w.k }); }
  // pieces that are too large for their District Kind get a wide street
  const cells = []; const v = Object.keys(ph.kinds).every(k => KINDS[k].era === 'v'), LX = v ? 330 : 900; const chop = c => { const u = N.longest(c.p).u, r = G.range(c.p, u), q = G.range(c.p, left(u)), L = r[1] - r[0], H = q[1] - q[0]; if (Math.max(L, H) < LX) return cells.push(c); const n = L > H ? u : left(u), z = cutCell(c, atShare(c.p, n, .5), n, v ? 10 : 20, out); z ? z.forEach(chop) : cells.push(c); }; out.cells.forEach(chop);
  const got = assign(S, cells, ph, out); out.cells = got; out.O2 = O2; out.mains = mainsNow; out.hard = hard;
  const near2 = (s, q, w) => s.some((a, i) => i && len(sub(near(q, s[i - 1], a), q)) < w), onMain = s => { const m = mix(s.a, s.b, .5); return M.some((z, k) => near2(mainsNow[k] || z.p, m, S.mw / 2 + 2.5)); }, onOld = s => distTo(mix(s.a, s.b, .5), S.O) < wb + 2.5, atWet = s => { const m = mix(s.a, s.b, .5); return S.obst.find(o => o.body.some(b => distTo(m, b) < 5.6)); }, onEdge = s => distTo(mix(s.a, s.b, .5), O2) < 2.5 && !atWet(s);
  got.forEach((c, i) => { // the smaller streets
    c.id = `${idx}.${i}`; const T = sides(c.p); T.forEach(s => { s.main = onMain(s); s.wet = !s.main && atWet(s); s.old = !s.main && onOld(s); s.edge = !s.main && !s.old && onEdge(s); }); c.T = T; const K_ = KINDS[c.kind], long = f => T.filter(f).sort((a, b) => b.L - a.L)[0]; c.o = { ...(K_.era === 'g' ? G.BASE : K_.era === 'c' ? N.BASE : { ...N.BASE, ...N.VILLAGE }), ...K_.o, seed: S.o.seed * 131 + idx * 17 + i, snap: S.snaps };
    const s = long(s => s.main) || long(s => s.old) || N.longest(c.p);
    c.out = { under: [], streets: [], greenWays: [], blocks: [], lots: [], buildings: [], trees: [], greens: [], squares: [], play: [], basin: [], hedge: [], ridges: [], circles: [], paths: [], o: c.o, outline: c.p };
    if (K_.era === 'g') { const a = S.o.axis === 'main' ? s : bestAxis(T, s, z => { const t = { streets: [], blocks: [] }; G.gridCell(c.p, z.u, c.o, t, 'g'); return t.blocks; }); G.gridCell(c.p, a.u, c.o, c.out, 'g'); }
  });
  // Contemporary: which side faces the park and which the busy road
  const con = got.filter(c => KINDS[c.kind].era === 'c'), nCon = ph.target * kinds_(ph, 'c'); let park = null;
  if (con.length && nCon >= 100) { const want = ph.park || 'edge', f = want === 'edge' ? s => s.edge : want === 'old' ? s => s.old : s => !s.main && !s.old && !s.edge; let b = null; for (const c of con) for (const s of c.T) if ((f(s) || (!b && s.edge)) && s.L > 90 && (!b || (f(s) && !b.ok) || s.L > b.s.L)) b = { c, s, ok: f(s) }; if (b) { park = { ...b, p: G.half(b.c.p, add(b.s.a, b.s.n, 40), neg(b.s.n)) }; b.c.land = G.clean(G.half(b.c.p, add(b.s.a, b.s.n, 50), b.s.n), .5); } }
  con.forEach(c => { const T = c.T, p = c.land || c.p, m = T.filter(s => s.main).sort((a, b) => b.L - a.L)[0] || T.filter(s => s.old).sort((a, b) => b.L - a.L)[0] || N.longest(p), mine = park && park.c === c; c.out.north = m; c.out.south = mine ? { ...park.s, a: add(park.s.a, park.s.n, 50) } : { a: add(centre(p), m.n, 1e6), n: neg(m.n), u: m.u }; c.o.axis = mine && area(p) > 60000; const u0 = mine ? park.s : S.o.axis === 'main' ? m : bestAxis(T.includes(m) ? T : [m], m, z => { const t = { streets: [], blocks: [], greenWays: [] }; N.cutSite(p, c.o, t, 'b', 0, z.u); return t.blocks; }); N.cutSite(p, c.o, c.out, 'b', 0, u0.u); });
  got.forEach(c => { if (KINDS[c.kind].era !== 'v') return; const T = c.T, thin = Math.min(...T.map(s => { const r = G.range(c.p, s.n); return r[1] - r[0]; })) < 104, s = thin ? N.longest(c.p) && T.slice().sort((a, b) => b.L - a.L)[0] : T.filter(s => s.old).sort((a, b) => b.L - a.L)[0] || T.filter(s => s.main).sort((a, b) => b.L - a.L)[0] || T.filter(s => !s.edge).sort((a, b) => b.L - a.L)[0] || N.longest(c.p), i = T.indexOf(s); c.o.Q = [...c.p.slice(i), ...c.p.slice(0, i)]; c.o.up = s.n; if (ph.edge === 'rows') c.o.net = 'rows'; const t = { ...c.out, blocks: [], circles: [] }; N.villageStreets(c.o, t); c.front = (ph.edge === 'rows' ? 1.1 : 1) * t.blocks.reduce((q, b) => { // only where the strip beside the street is deep enough for a house
      const f = b.front, u = f.u, n = left(u); if (f.one) return q + 19; const r = G.range(b.p, u), x0 = Math.max(r[0], dot(f.a, u)), x1 = Math.min(r[1], dot(f.a, u) + f.L); let k = 0; for (let x = x0 + 2; x < x1; x += 4) { const z = G.half(G.half(b.p, add([0, 0], u, x - .1), u), add([0, 0], u, x + .1), neg(u)); if (z.length > 2) { const y = G.range(z, n); if (y[1] - y[0] > 19) k += 4; } } return q + (x1 - x0 < 9 ? 0 : k); }, 0); });
  // backs of Lots towards the bank or the track: that side of a Block has no street
  if (S.obst.length) for (const c of got) for (const b of c.out.blocks) if (b.p.length > 2) for (const s of sides(b.p)) { const o = atWet(s); if (o && !o.street && s.L > 3 && !onMain(s)) (b.blind ||= []).push([s.a, s.b]); if (o) (b.wet ||= []).push(o); }
  // what the Blocks can hold
  const blocks = got.flatMap(c => c.out.blocks.filter(b => b.p.length > 2).map(b => { b.cell = c; b.A = area(b.p); const T = sides(b.p); b.main = T.some(s => s.L > 15 && onMain(s)); b.edge = T.some(s => s.L > 15 && onEdge(s) && !onMain(s)); b.old = T.some(s => s.L > 15 && onOld(s) && !onMain(s)); b.c = centre(b.p); return b; }));
  const am = amenities(S, ph, got, blocks, park, before, idx); let expect = am.main; { const nv = ph.target * kinds_(ph, 'v'); if (nv >= 12) expect -= 1 + Math.round(nv / 90) + 2 * Math.round(nv / 200); } for (const c of got) { const K_ = KINDS[c.kind]; expect += (K_.era === 'v' ? c.front : c.out.blocks.filter(b => !b.kind && b.p.length > 2).reduce((t, b) => t + (area(b.p) < 900 ? 0 : K_.front ? sides(b.p).reduce((q, s) => q + ((b.blind || []).some(z => distTo2(mix(s.a, s.b, .5), z) < .7) ? 0 : s.L), 0) : area(b.p)), 0)) * (K_.front ? K_.front / 100 : K_.net / 1e4); }
  return { ...out, blocks, am, park, expect };
}
const distTo2 = (q, z) => len(sub(near(q, z[0], z[1]), q));
const kinds_ = (ph, e) => Object.entries(ph.kinds).reduce((t, [k, s]) => t + (KINDS[k].era === e ? s : 0), 0);

// ---------- Amenities of a later Phase ----------
function amenities(S, ph, cells, blocks, park, before, idx) {
  const n = {}, list = [], R = (...k) => rnd(S.o.seed, 'am', idx, ...k), rank = ph.rank !== undefined ? ph.rank : S.o.borough ? 3 : Math.max(S.phases[0].town ? 1 : 0, rankOf(before + ph.target)), cap = {}, used = {}, land = {}; let main = 0;
  for (const c of cells) land[c.kind] = (land[c.kind] || 0) + area(c.p); for (const [k, s] of Object.entries(ph.kinds)) for (const [a, per] of Object.entries(KINDS[k].need)) n[a] = (n[a] || 0) + ph.target * s / per; S.due ||= {}; S.given ||= {}; const own = {}; for (const a in n) { own[a] = n[a]; n[a] = S.o.count === 'settlement' ? Math.max(0, Math.round((S.due[a] || 0) + n[a]) - (S.given[a] || 0)) : Math.round(n[a]); }
  if (park) { used[park.c.kind] = area(park.p); list.push({ k: 'park', p: park.p, c: park.c }); }
  const g = kinds_(ph, 'g'), con = kinds_(ph, 'c'), free = f => blocks.filter(b => !b.kind && b.p.length > 2 && f(b)), room = (b, A) => { const k = b.cell.kind, u = (used[k] || 0) + A; if (u > land[k] * (S.o.cap || .25)) return false; used[k] = u; return true; }, by = (l, f) => l.sort((a, b) => f(a) - f(b)), missed = [];
  const whole = (b, k) => { if (!b || !room(b, b.A)) { missed.push(k); return null; } b.kind = k; const z = { k, p: b.p, c: b.cell, b }; list.push(z); return z; };
  const part = (b, k, w, building) => { // a piece right across the Block, at the end that suits it
    if (!b) { missed.push(k); return null; } const s = N.longest(b.p), r = G.range(b.p, s.u), end = R(k, b.id) < .5 ? 1 : -1, L = r[1] - r[0]; if (L < w + 45) { if (b.A < w * 160 && room(b, b.A)) { b.kind = k; const z = { k, p: b.p, c: b.cell, b, building }; list.push(z); main++; return z; } missed.push(k); return null; }
    if (!room(b, b.A * w / L)) { missed.push(k); return null; } const at = end > 0 ? r[1] - w : r[0] + w, o = [s.u[0] * at, s.u[1] * at], site = G.half(b.p, o, end > 0 ? s.u : neg(s.u)), rest = G.half(b.p, o, end > 0 ? neg(s.u) : s.u), v = left(s.u), q = G.half(G.half(b.p, add(o, s.u, -.05), s.u), add(o, s.u, .05), neg(s.u)), h = G.range(q, v), seg = [add(o, v, h[0]), add(o, v, h[1])]; if (site.length < 3 || rest.length < 3) return null; b.p = G.clean(rest, .3); b.blind = [...(b.blind || []), seg]; b.A = area(b.p); const z = { k, p: site, c: b.cell, u: s.u, seg, building }; list.push(z); main++; return z; };
  if (g > 0) {
    const G_ = b => KINDS[b.cell.kind].era === 'g', sq = []; let left_ = n.square || 0; const nCh = n.church || 0;
    for (const b of by(free(b => G_(b) && b.A > 2600 && b.A < 14000), b => Math.abs(b.A - 5500) / 55 + (b.main ? 0 : 90) + (b.edge ? 60 : 0) + 40 * R('sq', b.id))) { if (sq.length >= left_) break; if (sq.every(s => len(sub(s.b.c, b.c)) > 230)) { const z = whole(b, 'square'); if (z) sq.push(z); } }
    let ch = 0; for (const z of sq) if (ch < nCh && z.b.A > 3200) { z.church = 1; ch++; main++; } for (; ch < nCh; ch++) { const z = whole(by(free(b => G_(b) && b.A > 2600 && b.A < 9000), b => b.A)[0], 'churchyard'); if (z) { z.church = 1; main++; } }
    for (let i = 0; i < (n.school || 0); i++) part(by(free(b => G_(b) && !b.blind && b.A > 6500), b => (b.main ? 200 : 0) + Math.min(...list.filter(z => z.k === 'school').map(z => -len(sub(centre(z.p), b.c))), 0) * .4 + 80 * R('sc', i, b.id))[0], 'school', 60);
    if (rank >= 1 && !S.once.townhall && !S.o.borough) { const z = part(by(free(b => G_(b) && !b.blind && b.A > 6000), b => Math.min(900, ...sq.map(s => len(sub(s.b.c, b.c)))) + (b.main ? 0 : 60))[0], 'town hall', 56); if (z) S.onceNow.townhall = 1; }
    if (rank >= 1 && !S.once.court) { const z = part(by(free(b => G_(b) && !b.blind && b.A > 6000 && b.main), b => 200 * R('co', b.id))[0], 'court', rank === 3 ? 86 : 54); if (z) S.onceNow.court = 1; }
    for (let i = 0; i < (n.park || 0); i++) { const a = by(free(b => G_(b) && b.edge && b.A > 7000), b => (b.cell.kind === 'villas' ? -400 : 0) + Math.abs(b.A - 15000) / 40 + 60 * R('pk', i, b.id))[0]; whole(a, 'park'); }
    if (rank >= 1 && !S.once.cemetery) { let need = (before + ph.target) * 20, z0 = null; for (let i = 0; i < 3 && need > 1500; i++) { const b = by(free(b => G_(b) && b.edge && b.A > 2500 && (used[b.cell.kind] || 0) + b.A <= land[b.cell.kind] * (S.o.cap || .25)), b => (b.main ? 150 : 0) + (z0 ? len(sub(b.c, z0.b.c)) : Math.abs(b.A - need) / 60 + 100 * R('ce', b.id)))[0]; if (z0 && b && len(sub(b.c, z0.b.c)) > 190) break; const z = whole(b, 'cemetery'); if (!z) break; z0 = z0 || z; need -= z.b.A; } if (z0) S.onceNow.cemetery = 1; }
    if (rank === 3) for (let i = 0; i < (n.market || 0); i++) part(by(free(b => b.cell.kind === 'tenements' && !b.blind && b.main && b.A > 7000), b => 200 * R('mh', i, b.id))[0], 'market hall', 60);
  }
  if (con > 0) { const C_ = b => KINDS[b.cell.kind].era === 'c', pk = park && centre(park.p);
    for (let i = 0; i < (n.square || 0) && !(g > 0); i++) whole(by(free(b => C_(b) && b.A < 9000), b => b.A / 60 + (b.main ? 0 : 90) + 40 * R('cs', i, b.id))[0], 'square');
    for (let i = 0; i < (n.school || 0) && !(g > 0); i++) { const z = whole(by(free(b => C_(b) && b.A > 5000), b => (pk ? len(sub(b.c, pk)) : 0) + (b.main ? 200 : 0) + 60 * R('cc', i, b.id))[0], 'school'); if (z) main++; }
    for (let i = 0; i < (n.kindergarten || 0); i++) part(by(free(b => C_(b) && !b.blind && b.A > 6000), b => (b.main ? 200 : 0) + 200 * R('ki', i, b.id))[0], 'kindergarten', 45); }
  // the village edge places its own three on Lots
  const vc = cells.filter(c => KINDS[c.kind].era === 'v'); if (vc.length) { const nv = ph.target * kinds_(ph, 'v'); vc.sort((a, b) => area(b.p) - area(a.p)); vc.forEach(c => c.o.want = { basin: 0, play: 0, kinder: 0 }); if (nv >= 12) { vc[0].o.want.basin = 1; } for (let i = 0; i < Math.round(nv / 90); i++) vc[i % vc.length].o.want.play++; for (let i = 0; i < Math.round(nv / 200); i++) vc[i % vc.length].o.want.kinder++; }
  return { own, list, main, missed, rank, asked: n, used, land };
}

// ---------- Lots and Placement of one Phase, and everything that is drawn ----------
function finish(S, ph, L, ks, part, wb, idx, before, last) {
  S.dry = S => S.obst.flatMap(o => o.body); const first = S.buildings.length, R = (...k) => rnd(S.o.seed, 'fin', idx, ...k), push = (r, k, l, x) => S.buildings.push({ r: [r], k, l, phase: idx, ...x }), rank = L.am.rank;
  S.rings.push(minus([L.O2], [S.O, ...S.dry(S)])); S.greens.push(...L.scraps); Object.assign(S.once, S.onceNow); for (const a in L.am.own) S.due[a] = (S.due[a] || 0) + L.am.own[a]; for (const z of L.am.list) { const k = z.k === 'market hall' ? 'market' : z.k; if (k !== 'churchyard') S.given[k] = (S.given[k] || 0) + 1; if (z.church) S.given.church = (S.given.church || 0) + 1; } S.onceNow = {};
  const fat = (rest, d) => offset(offset(rest, -d), d - .5).filter(p => Math.abs(area(p)) > 60);
  for (const s of S.snaps) if (s.from) S.streets.push(strip(s.from, s.q, s.w, 2));
  S.mains.forEach((m, k) => { if (L.mains[k]) S.rings.push(minus(or(lineBody(L.mains[k], S.mw)), [S.O])); });
  for (const c of L.cells) { const K_ = KINDS[c.kind], st = STOREYS[c.kind][rank], lv = x => st[0] + Math.floor(x * (st[1] - st[0] + 1)), out = c.out;
    if (K_.era === 'g') for (const b of out.blocks) { if (b.kind || b.p.length < 3) continue; if (area(b.p) < 900 || Math.min(...[0, 1].map(i => { const u = N.longest(b.p).u, r = G.range(b.p, i ? u : left(u)); return r[1] - r[0]; })) < 20) { S.greens.push(b.p); b.kind = 'scrap'; continue; }
      const r = rnd(c.o.seed, 'fill', b.id), oo = { ...c.o, storeys: st[1], ...(c.o.uneven ? r < .25 ? { rearShare: 0, odd: .65, wingL: 6 } : r < .75 ? {} : { rearShare: 1, odd: 0 } : {}) };
      tips(S, b, S.o.tips !== 'square'); const lots = G.lotsOf(b, oo); out.lots.push(...lots); (oo.garden || oo.kind === 'villa' ? S.greens : S.courts).push(G.insetBy(b.p, 0, oo.cut)); G.place(b, lots, oo, out); }
    if (K_.era === 'c') { c.o.st = st; for (const b of out.blocks) if (!b.kind) { if (area(b.p) < 900) { S.greens.push(b.p); b.kind = 'scrap'; continue; } N.fillBlock(b, c.o, out); const own = out.buildings.filter(z => z.block === b.id), keep = []; own.forEach(z => { if (keep.every(y => and([y.r[0]], [z.r[0]]).reduce((t, q) => t + Math.abs(area(q)), 0) < 1)) keep.push(z); else out.buildings.splice(out.buildings.indexOf(z), 1); }); } out.greens.forEach(z => S.greens.push(...z)); }
    if (K_.era === 'v') { c.o.far = c.o.Q.reduce((a, b) => { const f = q => dot(q, c.o.up) + .5 * Math.abs(dot(sub(q, centre(c.p)), left(c.o.up))); return f(b) > f(a) ? b : a; }); N.village(c.o, out); out.buildings = out.buildings.filter(z => z.k !== 'shed' || out.buildings.every(y => y.k === 'shed' || y.lot === undefined && 0 || and([y.r[0]], [z.r[0]]).reduce((t, q) => t + Math.abs(area(q)), 0) < 1)); out.greens.forEach(z => S.greens.push(...z)); S.basins.push(...out.basin); (out.amen || []).forEach(a => L.am.list.push({ ...a, done: 1 })); for (let i = 0; i < c.o.want.basin; i++) L.am.list.push({ k: 'rain basin', done: 1 }); for (let i = 0; i < c.o.want.play; i++) L.am.list.push({ k: 'playground', done: 1 }); }
    const roll = {}; for (const b of out.buildings) { const front = b.k === 'front', key = b.lot || b.block; if (front && K_.era === 'g') roll[key] = lv(R('st', c.id, key)); S.buildings.push({ r: b.r, k: b.k, l: K_.era === 'g' ? (front ? roll[key] : Math.max(1, (roll[key] || st[0]) - (c.kind === 'rows' ? 1 : 0))) : K_.era === 'v' && front ? (b.l > 2 ? st[1] + (rank ? 1 : 0) : lv(R('st', c.id, key))) : b.l, main: front || b.k === 'public', phase: idx, kind: c.kind, lot: b.lot }); }
    S.lots.push(...out.lots.map(l => ({ p: l.p }))); S.trees.push(...out.trees); S.play.push(...out.play); S.paths.push(...out.paths);
    for (const w of out.greenWays) { const u = unit(sub(w.p[1], w.p[0])), n = left(u); S.greens.push(...and([c.p], [strip(w.p[0], w.p[1], w.w - 18)])); for (let t = 8; t < len(sub(w.p[1], w.p[0])); t += 10) for (const y of [-15, -7, 7, 15]) { const q = add(add(w.p[0], u, t), n, y); if (inside(c.p, q)) S.trees.push(q); } }
    S.inner.push(...out.streets.map(s => ({ ...s, cell: c }))); }
  for (const z of L.am.list) if (!z.done) build(S, z, R, idx, rank, push); S.park = L.park || S.park; S.sites.push(...L.am.list.filter(z => z.p).map(z => ({ k: z.k, p: z.p, phase: idx, church: z.church })));
  // land between the streets that belongs to no Block turns green
  { const v = L.cells.every(c => KINDS[c.kind].era === 'v'); for (const c of L.cells) if (KINDS[c.kind].era === 'v') S.greens.push(...fat(minus([c.p], c.out.blocks.map(b => b.p)), 4.6)); const taken = [...S.squares, ...L.cells.flatMap(c => KINDS[c.kind].era === 'v' ? [c.p] : c.out.blocks.map(b => b.p)), ...L.am.list.filter(z => z.p).map(z => z.p), ...L.scraps, ...L.cells.flatMap(c => c.out.greenWays.map(w => strip(w.p[0], w.p[1], w.w)))]; S.islands.push(fat(minus(minus([L.O2], [S.O]), [...taken, ...S.dry(S), ...(S.station ? [S.station.site] : [])]), v ? 7.5 : 14.5)); }
  if (S.station && S.station.fresh) { S.station.fresh = false; S.greens2 = []; S.plazas.push(S.station.site); push(S.station.house, 'public', 2, { main: true, kind: 'amenity', what: 'station' }); S.sites.push({ k: 'station', p: S.station.site, phase: idx }); { const [W, D] = S.o.square || [27, 52]; if (D > 30) for (let x = -W + 7; x <= W - 7; x += 10) if (Math.abs(x) > 4) S.trees.push(add(add(S.station.B, S.station.u, x), S.station.n, D - 8)); if (W > 40) for (const k of [-1, 1]) S.greens2.push(box(add(add(S.station.B, S.station.u, k * (W / 2 + 4)), S.station.n, D / 2), S.station.u, -W / 2 + 10, W / 2 - 10, -D / 2 + 12, D / 2 - 12)); } }
  for (const c of S.cross) if (S.mains.some((m, k) => L.mains[k] && L.mains[k].some((q, i, a) => i && len(sub(near(c.q, a[i - 1], q), c.q)) < 4))) c.built = true;
  // ends of streets at the new edge: the next Phase can continue them
  const ends = []; for (const s of [...L.streets, ...L.cells.flatMap(c => c.out.streets)]) { const [a, b] = s.p; for (const [q, z] of [[a, b], [b, a]]) if (distTo(q, L.O2) < 6 && (!s.clip || inside(grow([s.clip], 4)[0], q))) ends.push({ q: near2ring(q, L.O2), d: unit(sub(q, z)), w: s.w }); }
  S.snaps = [...S.snaps.filter(s => distTo(s.q, L.O2) < 3), ...ends]; const M = S.mains;
  M.forEach((m, k) => { const z = L.mains[k]; if (!z) return; const e = z[z.length - 1]; if (S.obst.length) { if (z.length > 1 && len(sub(e, m.p[m.p.length - 1])) > 5) { const w = wayOf(S, m); let i = 1; while (i < w.length - 1 && len(sub(near(e, w[i - 1], w[i]), e)) > 1) i++; m.d = unit(sub(w[i], w[i - 1])); m.p = z.slice(); m.rest = w.slice(i); m.q = e; } m.built = m.p.length - 1; return; } if (len(sub(e, S.center)) > len(sub(m.p[m.p.length - 1], S.center)) + 5) { const r = unit(sub(e, S.center)), d = unit(add(add(m.d, r, .5), left(m.d), (rnd(S.o.seed, 'bend', idx, k) - .5) * .5)); m.p = [...z.slice(0, -1), e]; m.d = d; m.q = e; } });
  S.O = L.O2; const made = S.buildings.slice(first).filter(b => b.main).length; S.total += made; const byKind = {}; S.buildings.slice(first).forEach(b => { if (b.main) byKind[b.kind || 'amenity'] = (byKind[b.kind || 'amenity'] || 0) + 1; }); const haK = {}, netK = {}; L.cells.forEach(c => { haK[c.kind] = (haK[c.kind] || 0) + area(c.p) / 1e4; netK[c.kind] = (netK[c.kind] || 0) + (KINDS[c.kind].era === 'v' ? area(c.p) : c.out.blocks.filter(b => !b.kind && b.p.length > 2).reduce((t, b) => t + area(b.p), 0)) / 1e4; });
  const count = {}; L.am.list.forEach(z => { count[z.k] = (count[z.k] || 0) + 1; if (z.church) count.church = (count.church || 0) + 1; });
  S.phases.push({ ...ph, era: KINDS[Object.keys(ph.kinds)[0]].era === 'g' ? 'Gründerzeit' : 'Contemporary', kinds: Object.entries(byKind).map(([kind, n]) => ({ kind, n, ha: haK[kind], net: netK[kind] })), rank, asked: ph.target, made, expect: L.expect, total: S.total, amen: count, missed: L.am.missed, sides: ks.length, of: M.length, part, R: L.R, used: L.am.used, land: L.am.land, cells: L.cells, outline: L.O2 });
}
const near2ring = (q, ring) => ring.map((a, i) => near(q, a, ring[(i + 1) % ring.length])).reduce((a, b) => len(sub(b, q)) < len(sub(a, q)) ? b : a);
function tips(S, b, look) { // the sharp corner of a Block stays open as a small square, where the Block is under 24 m wide
  const n = b.p.length; for (let i = 0; i < n; i++) { const v = b.p[i], a = unit(sub(b.p[(i + n - 1) % n], v)), c = unit(sub(b.p[(i + 1) % n], v)), k = dot(a, c); if (k < .7) continue; const m = unit(add(a, c)), half = Math.sqrt((1 - k) / 2), d = 12 / half * Math.sqrt((1 + k) / 2); if (d > 70) continue; const o = add(v, m, d), T = G.half(b.p, o, neg(m)), r = G.half(b.p, o, m); if (r.length < 3 || area(r) < 2500) continue; (S.tipAt ||= []).push({ q: add(v, m, d), k }); if (look) return; S.squares.push(T); S.trees.push(...[.45, .75].map(t => add(v, m, d * t))); S.tipSquares++; b.p = G.clean(r, .4); return; }
}
function church(c, u, L, B) { const n = left(u), h = B / 2, w = B * .36; return or([box(c, u, -L / 2 + 6, L / 2 - 7, -w, w), box(c, u, L * .08, L * .08 + B * .42, -h, h), box(c, u, -L / 2, -L / 2 + 9, -4.8, 4.8), [add(add(c, u, L / 2 - 8), n, -w * .75), add(add(c, u, L / 2 - 2), n, -w * .6), add(c, u, L / 2), add(add(c, u, L / 2 - 2), n, w * .6), add(add(c, u, L / 2 - 8), n, w * .75)]])[0]; }
function build(S, z, R, idx, rank, push) {
  const s = N.longest(z.p), I = N.inset(z.p, 3), c = centre(z.p), treesIn = (n, f) => { const a = G.range(z.p, s.u), b = G.range(z.p, s.n); for (let i = 0; i < n; i++) { const q = add(add([0, 0], s.u, a[0] + (a[1] - a[0]) * R('x', z.k, c[0], i)), s.n, b[0] + (b[1] - b[0]) * R('y', z.k, c[0], i)); if (I.length > 2 && inside(I, q) && (!f || f(q))) S.trees.push([...q, 2.4 + R('r', i)]); } }, rows = d => { const J = N.inset(z.p, d); if (J.length > 2) sides(J).forEach(e => { for (let t = 0; t < e.L - 4; t += 9) S.trees.push(add(e.a, e.u, t)); }); }, pub = (r, l) => push(r, 'public', l, { main: true, kind: 'amenity', what: z.k });
  if (z.k === 'square' || z.k === 'churchyard') { (z.b && KINDS[z.c.kind].era === 'c' ? S.plazas : S.squares).push(z.p); rows(5); if (z.church) pub(church(c, s.u, 50, 26), 5); return; }
  if (z.k === 'park') { S.parks.push(z.p); treesIn(Math.round(area(z.p) / 110)); const r = G.range(z.p, s.u), e = t => add(add([0, 0], s.u, t), s.n, dot(c, s.n)); S.paths.push([e(r[0]), e(r[1])]); return; }
  if (z.k === 'cemetery') { S.cemeteries.push(z.p); for (const v of [s.u, s.n]) { const r = G.range(z.p, v), w = left(v), e = t => add(add([0, 0], v, t), w, dot(c, w)); S.paths.push([e(r[0] + 2), e(r[1] - 2)]); } rows(4); const q = N.inset(z.p, .5); S.walls.push([...q, q[0]]); return; }
  // the others have a building: along the street at the long side of the Block
  const u = z.u || s.u, n = z.u ? left(u) : s.n, r = G.range(z.p, u), v = G.range(z.p, n), W = r[1] - r[0], H = v[1] - v[0]; let [w, d, l] = { school: KINDS[z.c.kind].era === 'c' ? [W * .62, 17, 3] : [Math.min(W - 4, 56), 18, 3], 'town hall': [40, 30, 3], court: rank === 3 ? [70, 55, 3] : [40, 35, 3], 'market hall': [Math.min(W - 6, 85), H - 8, 1], kindergarten: [30, 18, 2] }[z.k];
  (z.k === 'market hall' || z.k === 'court' || z.k === 'town hall' ? S.plazas : S.greens).push(z.p); let done = false; for (let f = 1; f > .4 && !done; f -= .08) for (const [y, dx] of [0, -.15, .15, -.28, .28].flatMap(x => [4, 8, 12, (H - d * f) / 2, H - d * f - 6].map(y => [y, x]))) { if (done) break; const m = (r[0] + r[1]) / 2 + dx * W, q = box([0, 0], u, m - w * f / 2, m + w * f / 2, v[0] + y, v[0] + y + d * f), J = N.inset(z.p, 1.5); if (J.length > 2 && q.every(p => N.inside(J, p))) { pub(q, l); done = true; if (z.k === 'school') { const g = box([0, 0], u, m - w * f / 2, m - w * f / 2 + 14, v[0] + y + d * f, v[0] + y + d * f + 16); if (g.every(p => N.inside(J, p))) S.buildings.push({ r: [g], k: 'public', l, phase: idx, main: false, kind: 'amenity' }); } treesIn(z.k === 'market hall' ? 0 : 14, p => S.buildings.slice(-2).every(b => N.ptDistR ? true : !inside(grow(b.r, 3)[0], p))); break; } }
  if (!done) { S.failed.push(z.k); }
}

function generate(o) {
  const S = { o: { seed: 1, ragged: .07, tips: 'square', count: 'settlement', ...o }, mainW: 24, buildings: [], streets: [], rings: [], islands: [], lots: [], greens: [], courts: [], squares: [], plazas: [], parks: [], cemeteries: [], basins: [], water: [], trees: [], walls: [], play: [], paths: [], inner: [], phases: [], once: {}, onceNow: {}, forks: [], sites: [], failed: [], obst: [], zones: [], cross: [], lost: [], tipSquares: 0, total: 0 };
  if (o.mainW) S.mainW = o.mainW; firstPhase(S, o.phases[0]); S.total = S.phases[0].made; if (S.phases[0].town) S.once.townhall = 1;
  o.phases.slice(1).forEach((p, i, a) => laterPhase(S, p, i === a.length - 1));
  if (S.obst.length) lines(S); if (o.borough && o.beyond) S.ghost = beyond(S, o); if (S.obst.length) return S;
  // roads through the fields, or the streets of the city around a Borough
  S.roads = S.mains.map(m => { const e = m.p[m.p.length - 1]; return { p: [...m.p.slice(1), add(e, m.d, 2200)], w: o.borough ? m.w : 7 }; }); if (o.phases.length === 1) S.roads = S.old.streets.filter(s => s.out).map(s => ({ p: s.p, w: 5.5 }));
  if (o.phases.length > 1) { const w = o.borough ? 15 : 8; const add_ = S.phases[0].outline0 = offset(offset(minus([S.O], [S.first]), -5), 5); S.edge = and(minus(offset([S.O], w), [S.O]), grow(add_, w + 1)); if (o.borough) for (const s of S.snaps) S.roads.push({ p: [add(s.q, s.d, -2), add(s.q, s.d, 70)], w: s.w }); }
  return S;
}
// what lies outside a Borough: one more Phase that is only drawn, never counted
function beyond(S, o) {
  const A = area(S.O), r = Math.sqrt(A / Math.PI), d = o.beyondDeep || 230, T = generate({ ...o, beyond: null, station: o.station, phases: [...o.phases, { target: Math.round(Math.PI * ((r + d) ** 2 - r * r) / 1e4 * 15), kinds: { tenements: .75, rows: .25 }, ghost: true }] }), i = o.phases.length, L = T.phases[i], dist = p => distTo(centre(p), S.O);
  return { O: T.O, d, roads: T.roads, inner: T.inner, mains: T.mains, bridges: T.bridges, blocks: L.cells.flatMap(c => c.out.blocks.filter(b => b.p.length > 2).map(b => ({ p: b.p, d: dist(b.p), kind: b.kind }))), buildings: T.buildings.filter(b => b.phase === i && (b.k === 'front' || b.k === 'public')).map(b => ({ r: b.r, d: dist(b.r[0]), l: b.l })), edge: T.O };
}
// everything that is drawn of the river, the railway and the roads that go on
// the land beside the river and the railway is fixed from the start; what stands on it follows the Rank
function looks(S) { const r = S.phases[S.phases.length - 1].rank; for (const o of S.obst) if (o.v.look === 'rank') { if (o.k === 'river') o.bank = r >= 2 ? 'quay' : 'green'; else { o.v = { ...o.v, level: r >= 2 ? 'embankment' : 'ground' }; o.w = r >= 2 ? 26 : 12; o.real = OB.band(o.axis, o.w / 2, true); } } }
function lines(S) {
  looks(S);
  const o = S.o, dry = S.dry ? S.dry(S) : S.obst.flatMap(o => o.body); if (o.phases.length === 1) { routeAll(S); }
  S.roads = S.mains.map(m => ({ p: [...m.p.slice(1), ...m.rest], w: o.borough ? m.w : 7 })); for (const l of S.lost) S.roads.push({ p: l.p, w: 9 }); if (S.station && S.station.main) S.roads.push({ p: [S.station.main.p[1], ...(S.station.main.via || [])].slice(0, 2), w: 12 });
  const w = o.borough ? 15 : 8, add_ = offset(offset(minus([S.O], [S.first]), -5), 5); S.edge = o.phases.length > 1 ? minus(and(minus(offset([S.O], w), [S.O]), grow(add_, w + 1)), dry) : []; if (o.borough) for (const s of S.snaps) if (!dry.some(b => inside(b, add(s.q, s.d, 12)))) S.roads.push({ p: [add(s.q, s.d, -2), add(s.q, s.d, 70)], w: s.w });
  const town = offset([S.O], 60); // the bank is laid out only where the Settlement lies beside it
  for (const z of S.obst) { z.urban = and(z.body, offset([S.O], z.half + 4)); const inner = minus(z.body, OB.band(z.line, z.half - z.street)); z.quay = z.street ? and(inner, offset([S.O], z.street + 4)) : []; }
  for (const z of S.obst) if (z.bank === 'quay' || z.bank === 'green') for (const k of [1, -1]) { const L = OB.beside(z.axis, k * (z.w / 2 + (z.bank === 'quay' ? 2.6 : 7))); let left_ = 5; for (let i = 1; i < L.length; i++) { const l = len(sub(L[i], L[i - 1])), u = unit(sub(L[i], L[i - 1])); for (; left_ < l; left_ += z.bank === 'quay' ? 9 : 17) { const q = add(L[i - 1], u, left_); if (z.urban.some(b => inside(b, q)) && distTo(q, S.O) < z.half + 2 && S.cross.every(c => len(sub(c.q, q)) > z.w / 2 + 16 || Math.abs(dot(sub(q, c.q), left(c.n))) > 15)) S.trees.push([...q, z.bank === 'quay' ? 2.6 : 3]); } left_ -= l; } }
  S.bridges = S.roads.concat(S.mains.map(m => ({ p: m.p, w: S.mainW }))).flatMap(r => S.obst.map(o => { const w = or(lineBody(r.p, Math.max(r.w, 7))); return { o, r: and(w, o.real), land: and(w, o.body) }; })).filter(b => b.r.length); S.trees = S.trees.filter(t => !S.obst.some(o => o.real.some(b => inside(b, t))));
}
root.CityMix = { strip, sides, inner2: N.inside, generate, KINDS, STOREYS, RANKS, LIMITS, area, sum, and, or, minus, grow, inside, offset, near, distTo, centre };
if (node) module.exports = root.CityMix;
})(typeof window !== 'undefined' ? window : globalThis);
