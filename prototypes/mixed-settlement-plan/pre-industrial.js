// PROTOTYPE, throwaway. Copied from prototype/pre-industrial-plan, with the church sizes of the Amenities ticket and the planned town's church inside the rows.
// Pre-industrial plan: Growth -> Streets -> Blocks -> Lots -> Placement, all in metres.
(function (root) {
const C = root.ClipperLib || require('./clipper.js'), K = 1000;
// ---------- helpers ----------
function rnd(seed, ...key) { let h = 2166136261 ^ seed; for (const ch of key.join('|')) { h ^= ch.charCodeAt(0); h = Math.imul(h, 16777619); } h ^= h >>> 15; h = Math.imul(h, 2246822507); h ^= h >>> 13; h = Math.imul(h, 3266489909); h ^= h >>> 16; return (h >>> 0) / 4294967296; }
const add = (a, b, k = 1) => [a[0] + b[0] * k, a[1] + b[1] * k], sub = (a, b) => [a[0] - b[0], a[1] - b[1]], dot = (a, b) => a[0] * b[0] + a[1] * b[1], cross = (a, b) => a[0] * b[1] - a[1] * b[0], len = a => Math.hypot(a[0], a[1]);
const mul = (a, k) => [a[0] * k, a[1] * k], unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; }, left = a => [-a[1], a[0]], turn = (a, r) => [a[0] * Math.cos(r) - a[1] * Math.sin(r), a[0] * Math.sin(r) + a[1] * Math.cos(r)], mix = (a, b, t) => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t];
const area = p => { let a = 0; p.forEach((q, i) => { const r = p[(i + 1) % p.length]; a += q[0] * r[1] - r[0] * q[1]; }); return a / 2; };
const mean = p => p.reduce((s, q) => add(s, q, 1 / p.length), [0, 0]);
function half(p, o, n) { const r = []; for (let i = 0; i < p.length; i++) { const a = p[i], b = p[(i + 1) % p.length], da = dot(sub(a, o), n), db = dot(sub(b, o), n); if (da >= 0) r.push(a); if (da * db < 0) r.push(mix(a, b, da / (da - db))); } return r; }
const toC = p => p.map(q => ({ X: Math.round(q[0] * K), Y: Math.round(q[1] * K) })), fromC = p => p.map(q => [q.X / K, q.Y / K]);
function bool(op, A, B) { const c = new C.Clipper(), out = new C.Paths(); c.AddPaths(A.map(toC), C.PolyType.ptSubject, true); if (B.length) c.AddPaths(B.map(toC), C.PolyType.ptClip, true); c.Execute(C.ClipType[op], out, C.PolyFillType.pftNonZero, C.PolyFillType.pftNonZero); return out.map(fromC); }
const and = (a, b) => bool('ctIntersection', a, b), minus = (a, b) => bool('ctDifference', a, b), or = a => bool('ctUnion', a, []);
function grow(polys, d) { const o = new C.ClipperOffset(2, 100), out = new C.Paths(); o.AddPaths(polys.map(toC), C.JoinType.jtRound, C.EndType.etClosedPolygon); o.Execute(out, d * K); return out.map(fromC); }
const inside = (p, q) => { let c = false; for (let i = 0, j = p.length - 1; i < p.length; j = i++) if ((p[i][1] > q[1]) !== (p[j][1] > q[1]) && q[0] < (p[j][0] - p[i][0]) * (q[1] - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0]) c = !c; return c; };
const near = (q, a, b) => { const d = sub(b, a), t = Math.max(0, Math.min(1, dot(sub(q, a), d) / (dot(d, d) || 1))); return add(a, d, t); };
const disc = (c, r, n = 14) => Array.from({ length: n }, (_, i) => add(c, [Math.cos(i * 2 * Math.PI / n), Math.sin(i * 2 * Math.PI / n)], r));
const box = (c, u, x0, x1, y0, y1) => { const n = left(u); return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]].map(([x, y]) => add(add(c, u, x), n, y)); };
const lengthOf = p => p.reduce((s, q, i) => i ? s + len(sub(q, p[i - 1])) : 0, 0);
function along(p, t) { for (let i = 1; i < p.length; i++) { const L = len(sub(p[i], p[i - 1])); if (t <= L || i === p.length - 1) return { q: mix(p[i - 1], p[i], Math.min(1, t / (L || 1))), u: unit(sub(p[i], p[i - 1])) }; t -= L; } }
// a street as a polygon; its width can change from point to point
function body(s, more = 0) { const r = [], w = i => (Array.isArray(s.w) ? s.w[i] : s.w) / 2 + more; s.p.forEach((a, i) => { r.push(disc(a, w(i))); if (i) { const b = s.p[i - 1], n = left(unit(sub(a, b))); const q = [add(b, n, -w(i - 1)), add(a, n, -w(i)), add(a, n, w(i)), add(b, n, w(i - 1))]; r.push(area(q) < 0 ? q.reverse() : q); } }); return r; }

// ---------- Growth: the centre and the Main Streets ----------
// a bent street from a towards direction d: every step turns a little, and slowly swings back
function wander(o, key, a, d, L, bend = 1, step = 17) { const p = [a], n = Math.max(1, Math.round(L / step)); let t = 0, u = d; for (let i = 0; i < n; i++) { t = t * .55 + (rnd(o.seed, key, i) - .5) * .5 * o.bend * bend; u = unit(add(turn(u, t), d, .25)); p.push(add(p[i], u, L / n)); } return p; }
function widths(o, key, n, w, wild = 1) { let v = 0; return Array.from({ length: n }, (_, i) => { v = v * .5 + (rnd(o.seed, 'w', key, i) - .5) * 1.0 * o.uneven * wild; return w * Math.max(.62, 1 + v); }); }
const FORMS = {
  // the road forks, runs round a long green and joins again
  green(o, out) {
    const R = (...k) => rnd(o.seed, 'g', ...k), a = R('a') * Math.PI, d = [Math.cos(a), Math.sin(a)], n = left(d), L = o.greenL, mid = [];
    const N = 12, bow = (R('bow') - .5) * L * .22, fat = .42 + .16 * R('fat'); for (let i = 0; i <= N; i++) { const t = i / N; mid.push(add(add([0, 0], d, (t - .5) * L), n, bow * (1 - 4 * (t - .5) ** 2))); }
    const side = k => mid.map((q, i) => { const t = i / N, x = t < fat ? t / fat : (1 - t) / (1 - fat), f = Math.sqrt(Math.max(0, x)) * .62 + x * .38; return add(q, n, k * (f * (o.greenW + o.main) / 2) * (1 + (R(k, i) - .5) * .12)); });
    out.streets.push({ p: side(1), w: o.lane, main: true }, { p: side(-1), w: o.lane, main: true });
    const e0 = unit(sub(mid[0], mid[1])), e1 = unit(sub(mid[N], mid[N - 1]));
    for (const [q, e, k] of [[mid[0], e0, 'e0'], [mid[N], e1, 'e1']]) { const p = wander(o, k, q, e, o.arm + 200); cutOut(out, p, o.arm, o.main * .8, o, k); }
    out.axis = mid; out.centre = mid[Math.round(N * fat)]; out.greenLine = mid;
    const lane = R('lane') * .3 + .35, q = side(1)[Math.round(N * lane)]; if (o.fieldLane) cutOut(out, wander(o, 'fl', q, n, 170), 0, 5, o, 'fl');
  },
  // two rows of farms on one bent road that widens at the church
  road(o, out) {
    const R = (...k) => rnd(o.seed, 'r', ...k), a = R('a') * Math.PI, d = [Math.cos(a), Math.sin(a)], L = o.roadL;
    const p1 = wander(o, 'r1', [0, 0], d, L / 2 + 200, .8), p2 = wander(o, 'r2', [0, 0], [-d[0], -d[1]], L / 2 + 200, .8);
    cutOut(out, p1, L / 2, o.main, o, 'r1', true); cutOut(out, p2, L / 2, o.main, o, 'r2', true); out.centre = [0, 0];
    const k = R('s') < .5 ? 1 : -1; cutOut(out, wander(o, 'fl', [0, 0], [-d[1] * k, d[0] * k], 200), 30, 5.5, o, 'fl'); churchBeside(o, out, [0, 0], d, -k);
  },
  // crooked lanes that meet at the church
  crossing(o, out) {
    const R = (...k) => rnd(o.seed, 'x', ...k), a = R('a') * Math.PI * 2, n = o.arms; let last;
    const angs = Array.from({ length: n }, (_, i) => a + (i + (R('j', i) - .5) * .45) * 2 * Math.PI / n);
    // two roads cross at the centre; the others leave one of them a little further out, so no more than four meet
    const built = [], starts = angs.map(() => [0, 0]);
    angs.forEach((t, i) => { const d = [Math.cos(t), Math.sin(t)]; let from = [0, 0]; if (i > 1 && o.stagger) { const near = built.slice(0, 2).sort((x, y) => dot(y.d, d) - dot(x.d, d))[0], z = along(near.p, o.stagger * (.6 + .8 * R('from', i))); from = z.q; } starts[i] = from;
      const p = wander(o, 'x' + i, from, d, o.reach * 1.7 - len(from), 1); built.push({ p, d }); cutOut(out, p, o.reach * (o.armsBuilt || .9) * (.85 + .3 * R('len', i)) - len(from) * .7, i < 2 ? o.main : (o.main + o.lane) / 2, o, 'x' + i, i < 2); });
    if (o.market) market(o, out, angs);
    // a lane right round the place, from road to road; it bends out round the churchyard
    if (o.ring) { const N = 26, c = Array.from({ length: N }, (_, k) => { const t = a + k * 2 * Math.PI / N; return [Math.cos(t), Math.sin(t) / (o.oval || 1)].map((v, x) => v * o.reach * o.ring * (.93 + [1, 2, 3, 5].reduce((s, m) => s + [0, .1, .13, .09, 0, .04][m] * Math.cos(m * t + 6.28 * R('rg', m)), 0) + .05 * R('rh', k)) + (R('ro', x) - .5) * o.reach * .2); }).map(q => { const y = o.market && out.yards[0]; if (!y || !inside(grow([y.p], 24)[0], q)) return q; const w = unit(y.c), v = add(q, w, inside(grow([y.p], 3)[0], q) || dot(sub(q, y.c), w) > -10 ? 40 : 0), e = grow([y.p], 3)[0]; if (v[0] === q[0]) return q; return e.map((a, i) => near(v, a, e[(i + 1) % e.length])).reduce((a, b) => len(sub(a, v)) < len(sub(b, v)) ? a : b); }); const cut = o.ringCut ? Math.floor(R('rc') * N) : -1; let run = [];
      for (let k = 0; k <= N * 2; k++) { const i = k % N; if (cut >= 0 && (i - cut + N) % N < o.ringCut * N) { if (run.length > 3) { out.streets.push({ p: run, w: widths(o, 'ring' + k, run.length, o.lane), id: 'rl' }); break; } run = []; } else { run.push(c[i]); if (cut < 0 && k === N) { out.streets.push({ p: run, w: widths(o, 'ring', run.length, o.lane), id: 'rl' }); break; } } } }
    out.centre = [0, 0];
    if (!o.market) { let g = 0, best = 0; const s = [...angs].map(t => ((t % (2 * Math.PI)) + 2 * Math.PI) % (2 * Math.PI)).sort((x, y) => x - y); s.forEach((t, i) => { const e = i + 1 < s.length ? s[i + 1] : s[0] + 2 * Math.PI; if (e - t > g) { g = e - t; best = (e + t) / 2; } }); churchYard(o, out, clearSpot(out, [0, 0], [0, .25, -.25, .5, -.5, .8, -.8, 1.2, -1.2, 1.7, -1.7, 2.3, -2.3, 3.1].map(t => [Math.cos(best + t), Math.sin(best + t)]), o.churchOff - 9, 27)); }
  },
  // the through road splits into arms between two gates and joins again; market and church stand between them
  spindle(o, out) {
    const R = (...k) => rnd(o.seed, 's', ...k), a = R('a') * Math.PI, d = [Math.cos(a), Math.sin(a)], n = left(d), L = o.townL, N = Math.round(L / 12), arms = [-1.5, -.5, .5, 1.5].slice(o.spArms === 3 ? 1 : 0), G = o.armGap, bow = (R('b') - .5) * L * .25;
    const off = o.spArms === 3 ? -.5 : 0, at = (t, k) => { const f = Math.min(1, 1.9 * Math.sqrt(Math.max(0, t * (1 - t))) ); return add(add([0, 0], d, (t - .5) * L), n, bow * (1 - 4 * (t - .5) ** 2) + (k + off) * G * f + (R('n', k, Math.round(t * N)) - .5) * 4 * o.bend); };
    const lines = arms.map(k => Array.from({ length: N + 1 }, (_, i) => at(i / N, k))); lines.forEach((p, i) => { p[0] = lines[1][0]; p[N] = lines[1][N]; out.streets.push({ p, w: widths(o, 'sp' + i, N + 1, i === 1 ? o.main : o.lane), main: i === 1 || i === 2, id: 'arm' + i }); });
    for (const [q, e, k] of [[lines[1][0], [-d[0], -d[1]], 'g0'], [lines[1][N], d, 'g1']]) cutOut(out, wander(o, k, q, e, 170), 28, o.main, o, k);
    // market between the two middle arms, church on the other side of it
    const m0 = Math.round(N * (.27 + .07 * R('m'))), m1 = m0 + Math.max(2, Math.round(o.marketL / 12)), A = lines[1].slice(m0, m1 + 1), B = lines[2].slice(m0, m1 + 1); let q = [...A, ...B.reverse()]; if (area(q) < 0) q.reverse(); out.squares.push({ p: q, kind: 'market' }); out.centre = mean(q);
    const c0 = Math.min(m1 + 2, N - 5), c1 = Math.min(N - 2, c0 + 4); let cy = [...lines[1].slice(c0, c1 + 1), ...lines[2].slice(c0, c1 + 1).reverse()]; if (area(cy) < 0) cy.reverse(); out.streets.push({ p: [lines[1][c0], lines[2][c0]], w: o.lane, main: false }, { p: [lines[1][c1], lines[2][c1]], w: o.lane, main: false }); out.yards.push({ p: cy, c: mean(cy), u: d, town: true, whole: true });
    // cross lanes, each at its own place
    for (let i = 0; i + 1 < lines.length; i++) { let x = 3; while (x < N - 2) { const j = Math.round(x + (R('c', i, x) - .5) * 2), k = Math.max(3, Math.min(N - 3, j + Math.round((R('sh', i, x) - .5) * 2))); if (!(i === 1 && j > m0 - 3 && j < c1 + 2)) out.streets.push({ p: [lines[i][Math.min(N - 3, j)], mix(lines[i][Math.min(N - 3, j)], lines[i + 1][k], .5).map(v => v + (R('cb', i, x, v > 0) - .5) * 4), lines[i + 1][k]], w: o.alley }); x += Math.max(3, Math.round(o.cross / 12 * (.8 + .5 * R('cx', i, x)))); } }
    out.townhall = true;
  },
  // planned at one go: parallel streets along a slope, a few cross streets, one market
  planned(o, out) {
    const R = (...k) => rnd(o.seed, 'p', ...k), a = R('a') * Math.PI, d = [Math.cos(a), Math.sin(a)], n = left(d), rows = o.rows, G = o.rowGap, L = o.townL, c1 = (R('c1') - .5) * .5, N = Math.round(L / 14);
    const W = (x, y) => add(add([0, 0], d, x), n, y + c1 * L * .28 * (1 - (2 * x / L) ** 2) + (R('row', Math.round(y)) - .5) * 1.5), Y = Array.from({ length: rows }, (_, i) => (i - (rows - 1) / 2) * G);
    Y.forEach((y, i) => out.streets.push({ p: Array.from({ length: N + 1 }, (_, k) => W((k / N - .5) * L, y)), w: i === (rows >> 1) ? o.main : o.lane, main: i === (rows >> 1), id: 'row' + i }));
    const xs = [-L / 2, ...Array.from({ length: Math.max(0, Math.round(L / o.cross) - 1) }, (_, i, m = Math.round(L / o.cross)) => (-.5 + (i + 1) / m) * L + (R('x', i) - .5) * 10), L / 2];
    xs.forEach((x, i) => { const p = []; for (let k = 0; k < rows; k++) p.push(W(x, Y[k])); out.streets.push({ p, w: i === 0 || i === xs.length - 1 ? o.lane : o.lane * .9 }); });
    const mr = rows >> 1; for (const [x, s] of [[-L / 2, -1], [L / 2, 1]]) cutOut(out, wander(o, 'pg' + s, W(x, Y[mr]), [d[0] * s, d[1] * s], 170), 22, o.main, o, 'pg' + s);
    const mx = xs[Math.max(1, xs.length >> 1)] , x0 = xs.length > 2 ? mx : 0, w = o.marketL, side = mr - 1, q = [W(x0, Y[mr]), W(x0 + w / 2, Y[mr]), W(x0 + w, Y[mr]), W(x0 + w, Y[side]), W(x0 + w / 2, Y[side]), W(x0, Y[side])]; if (area(q) < 0) q.reverse(); out.squares.push({ p: q, kind: 'market' }); out.centre = mean(q); out.townhall = true;
    const x2 = x0 + w, x3 = x2 + 60, up = side, lo = mr; if (x3 < L / 2 - 12) { out.streets.push({ p: [W(x2, Y[mr]), W(x2, Y[side])], w: o.lane }, { p: [W(x3, Y[mr]), W(x3, Y[side])], w: o.alley || 4 }); let cy = [W(x2, Y[mr]), W((x2 + x3) / 2, Y[mr]), W(x3, Y[mr]), W(x3, Y[side]), W((x2 + x3) / 2, Y[side]), W(x2, Y[side])]; if (area(cy) < 0) cy.reverse(); out.yards.push({ p: cy, c: mean(cy), u: d, town: true, whole: true }); } else { const xw = x0 - 60; out.streets.push({ p: [W(xw, Y[mr]), W(xw, Y[side])], w: o.alley || 4 }); let cy = [W(xw, Y[mr]), W((xw + x0) / 2, Y[mr]), W(x0, Y[mr]), W(x0, Y[side]), W((xw + x0) / 2, Y[side]), W(xw, Y[side])]; if (area(cy) < 0) cy.reverse(); out.yards.push({ p: cy, c: mean(cy), u: d, town: true, whole: true }); }
  },
};
function cutOut(out, p, L, w, o, key, main = true) { // built up to L, beyond that a road through the fields
  const a = [p[0]]; let t = 0, i = 1; for (; i < p.length; i++) { const s = len(sub(p[i], p[i - 1])); if (t + s > L + 1) break; t += s; a.push(p[i]); }
  if (a.length > 1) out.streets.push({ p: a, w: widths(o, key, a.length, w), main, id: key }); if (i < p.length) out.streets.push({ p: p.slice(a.length - 1), w: Math.min(w, 5.5), out: true, id: key + 'o' });
}
// the first place, going outwards, where a churchyard of radius r touches no street
function clearSpot(out, from, dirs, off, r) { const road = or(out.streets.flatMap(s => body(s, .5)).concat(out.squares.map(q => q.p))); for (let k = 0; k < 24; k++) for (const d of dirs) { const c = add(from, d, off + k * 3); if (!and([disc(c, r)], road).length) return c; } return add(from, dirs[0], off); }
function churchYard(o, out, c, town, u) { const r = town ? 18.4 : 19, long = town ? 1.7 : 1.25, e = u || unit([1, .25 * (rnd(o.seed, 'east') - .5)]), n = left(e); out.yards.push({ p: Array.from({ length: 11 }, (_, i) => { const a = i * 2 * Math.PI / 11, k = .9 + .2 * rnd(o.seed, 'cy', i); return add(add(c, e, Math.cos(a) * r * long * k), n, Math.sin(a) * r * k); }), c, u: e, town }); }
function churchBeside(o, out, q, d, k) { const n = left(d); churchYard(o, out, clearSpot(out, q, [mul(n, k)], o.main / 2 + 20, 24), false); }
function market(o, out, angs) { // a crooked rectangle at the place where the Main Streets meet
  const R = (...k) => rnd(o.seed, 'mk', ...k), t = angs[0], u = [Math.cos(t), Math.sin(t)], w = o.marketL, h = o.marketW, j = k => (R(k) - .5) * 5, n = left(u);
  const q = [[-w * .45 + j(1), -h / 2 + j(2)], [w * .55 + j(3), -h / 2 + j(4)], [w * .55 + j(5), h / 2 + j(6)], [-w * .45 + j(7), h / 2 + j(8)]].map(([x, y]) => add(add([0, 0], u, x), n, y));
  out.squares.push({ p: q, kind: 'market' }); out.townhall = true; const k = R('side') < .5 ? 1 : -1, m0 = add([0, 0], u, w * .05), c = clearSpot(out, m0, [0, .2, -.2, .35, -.35, .7, -.7].flatMap(t => [turn(mul(n, k), t), turn(mul(n, -k), t)]), h / 2 + 30, 30); churchYard(o, out, c, true, unit(add([1, .1], u, .4)));
  // a lane right round the churchyard
  const y = out.yards[out.yards.length - 1], ring = grow([y.p], 3)[0].filter((_, i, a) => i % Math.max(1, Math.round(a.length / 11)) === 0); out.streets.push({ p: [...ring, ring[0]], w: 6, id: 'ring' }); const m = add(m0, unit(sub(c, m0)), h / 2 - 1), c0 = ring.reduce((b, z) => len(sub(z, m)) < len(sub(b, m)) ? z : b); out.streets.push({ p: [m, c0], w: 5 });
}

// ---------- Streets: guided growth ----------
function segments(out) { const r = []; out.streets.forEach((s, k) => s.p.forEach((a, i) => { if (i) r.push({ a: s.p[i - 1], b: a, k, w: Array.isArray(s.w) ? (s.w[i] + s.w[i - 1]) / 2 : s.w, out: s.out }); })); return r; }
function growth(o, out) {
  const R = (...k) => rnd(o.seed, 'gr', ...k); let segs = segments(out), made = 0; const nodes = out.streets.flatMap(s => s.out ? [] : [s.p[0]]); const todo = [], push = (k, s) => { const L = lengthOf(s.p); let t = o.junction * (.45 + .5 * R('t0', k)), i = 0; while (t < L - 12) { for (const side of [1, -1]) todo.push({ k, t: t + (R('ts', k, i, side) - .5) * o.junction * .5, side, pr: len(along(s.p, t).q) + 40 * R('pr', k, i, side) + 15 * (s.depth || 0), depth: (s.depth || 0) + 1, id: `${k}.${i}.${side}` }); t += o.junction * (.75 + .6 * R('t', k, i)); i++; } };
  out.streets.forEach((s, k) => { if (!s.out && s.id !== 'ring') push(k, s); });
  const blocked = q => out.yards.some(y => inside(grow([y.p], 5)[0], q)) || out.squares.some(z => inside(z.p, q)), shape = q => { const a = o.oval || 1; return len([q[0], q[1] * a]) < o.reach * (.88 + .24 * rnd(o.seed, 'rag', Math.round(Math.atan2(q[1], q[0]) * 3))); };
  const total = () => out.streets.reduce((t, s) => t + (s.out ? 0 : lengthOf(s.p)), 0);
  while (todo.length && made < o.maxStreets && !(o.enough && total() > o.enough)) {
    todo.sort((a, b) => b.pr - a.pr); const c = todo.pop(), s = out.streets[c.k], z = along(s.p, Math.max(5, Math.min(lengthOf(s.p) - 5, c.t))); if (c.depth > 4 || !shape(z.q) || nodes.some(q => len(sub(q, z.q)) < o.gapStreets * .45)) continue;
    for (let attempt = 0; attempt < o.attempts; attempt++) if (tryLane(c, s, z, attempt)) break;
  }
  function tryLane(c, s, z, attempt) {
    const id = c.id + '#' + attempt; let d = turn([z.u[1] * -c.side, z.u[0] * c.side], (R('a', id) - .5) * (.5 + .35 * attempt) * o.bend), p = [z.q], ok = false, t = 0;
    const own = segs.filter(g => g.k === c.k), min = o.gapStreets * .62;
    for (let i = 0; i < 14; i++) {
      const L = 13 + 7 * R('l', id, i), q0 = p[p.length - 1]; t = t * .5 + (R('b', id, i) - .5) * .42 * o.bend; let e = turn(d, t);
      if (o.guide) { const r = unit(sub(q0, out.centre)), g = [r, left(r), [-r[0], -r[1]], [r[1], -r[0]]].reduce((a, b) => dot(b, e) > dot(a, e) ? b : a); e = unit(add(e, g, o.guide)); }
      let q = add(q0, e, L), join = null;
      // a street straight ahead or close by pulls the lane towards it
      for (const g of segs) { if (i === 0 && g.k === c.k) continue; const D = sub(g.b, g.a), E = sub(q, q0), den = cross(E, D); if (Math.abs(den) > 1e-6) { const a = cross(sub(g.a, q0), D) / den, b = cross(sub(g.a, q0), E) / den; if (a > 0 && a <= 1.02 && b >= 0 && b <= 1 && (!join || a < join.a)) join = { a, q: add(g.a, D, b), g }; } }
      if (!join) { let best = o.snap; for (const g of segs) { if (i === 0 && (g.k === c.k)) continue; const m = near(q, g.a, g.b), l = len(sub(m, q)); if (l < best && dot(sub(m, q0), e) > 0) { best = l; join = { q: m, g }; } } }
      if (join && !join.g.out) { const v = unit(sub(join.q, q0)), D = unit(sub(join.g.b, join.g.a)); if (Math.abs(dot(v, D)) < .8 && len(sub(join.q, q0)) > 5) { p.push(join.q); ok = !(join.g.k === c.k && lengthOf(p) < o.junction * 2); } break; }
      if (join || [.25, .5, .75, 1].some(f => blocked(mix(q0, q, f)))) break;
      const close = segs.some(g => len(sub(near(q, g.a, g.b), q)) < min && !(i < 3 && g.k === c.k) && !g.out && Math.abs(dot(unit(sub(g.b, g.a)), e)) > .6); if (close && i > 0) break;
      if (!shape(q)) { ok = p.length > 2 && R('dead', id) < o.deadEnds; break; } p.push(q); d = e;
    }
    if (!ok || lengthOf(p) < o.gapStreets * .8) return false;
    // both sides need room for Lots: look left and right from the middle of the lane
    const room = [.35, .5, .65].every(f => { const m = along(p, lengthOf(p) * f), q = m.q; return segs.every(g => g.out || len(sub(near(q, g.a, g.b), q)) > min || Math.abs(dot(unit(sub(g.b, g.a)), m.u)) < .55); }); if (!room) return false;
    const st = { p, w: widths(o, 'gr' + c.id, p.length, c.depth > 1 ? (o.alley || o.lane) : o.lane), depth: c.depth, id: 'g' + made }; out.streets.push(st); segs = segments(out); push(out.streets.length - 1, st); nodes.push(p[0], p[p.length - 1]); made++; return true;
  }
}

// links the open ends of lanes and roads to the nearest street or to each other, so that lanes run on in loops
function linkEnds(o, out) {
  const ends = () => out.streets.map((s, k) => ({ s, k, q: s.p[s.p.length - 1], u: unit(sub(s.p[s.p.length - 1], s.p[s.p.length - 2])) })).filter(e => !e.s.out && e.s.id !== 'ring' && segments(out).every(g => g.out || g.k === e.k || len(sub(near(e.q, g.a, g.b), e.q)) > 3));
  const tried = new Set(); for (let n = 0; n < 40; n++) {
    const all = ends(), e = all.filter(e => !tried.has(e.s.id)).sort((a, b) => len(a.q) - len(b.q))[0]; if (!e) break; tried.add(e.s.id); const segs = segments(out).filter(g => !g.out), min = o.gapStreets * .55;
    const goals = [...all.filter(z => z !== e).map(z => ({ q: z.q, k: z.k, bonus: 25 })), ...segs.filter(g => g.k !== e.k).flatMap(g => [.25, .75].map(f => ({ q: mix(g.a, g.b, f), k: g.k, v: unit(sub(g.b, g.a)), bonus: 0 })))].map(z => ({ ...z, d: len(sub(z.q, e.q)) })).filter(z => z.d > 32 && z.d < o.link).sort((a, b) => a.d - a.bonus - b.d + b.bonus);
    for (const z of goals) { const w = unit(sub(z.q, e.q)); if (dot(w, e.u) < -.35 || (z.v && Math.abs(dot(w, z.v)) > .75)) continue; const m = mix(e.q, z.q, .5), away = unit(sub(m, out.centre)), bow = z.d * (.1 + .12 * rnd(o.seed, 'lk', e.s.id)), P = t => add(mix(e.q, z.q, t), away, 4 * t * (1 - t) * bow), N = Math.max(2, Math.round(z.d / 17)), p = Array.from({ length: N + 1 }, (_, i) => P(i / N));
      const clear = p.slice(1).every((b, i) => segs.every(g => { const a = p[i], D = sub(g.b, g.a), E = sub(b, a), den = cross(E, D); if (Math.abs(den) < 1e-6) return true; const x = cross(sub(g.a, a), D) / den, y = cross(sub(g.a, a), E) / den; return !(x > (i ? 0 : .02) && x < (i === N - 1 ? .98 : 1) && y >= 0 && y <= 1); })) && [.3, .5, .7].every(t => segs.every(g => len(sub(near(P(t), g.a, g.b), P(t))) > Math.min(min, z.d * .27))) && p.every(q => out.yards.every(y => !inside(grow([y.p], 7)[0], q)));
      if (!clear) continue; out.streets.push({ p, w: widths(o, 'lk' + n, p.length, o.lane), id: 'lk' + n, depth: 2 }); break; }
  }
}

// ---------- Blocks ----------
function blocksOf(o, out) {
  const inn = out.streets.filter(s => !s.out), road = or(inn.flatMap(s => body(s)).concat(out.squares.map(q => q.p))), roads = or(road.concat(out.streets.filter(s => s.out).flatMap(s => body(s))));
  let land = or(inn.flatMap(s => body(s, o.depthOut)).concat(out.squares.map(q => grow([q.p], o.depthOut)[0]), out.yards.map(y => grow([y.p], 4)[0]))); land = grow(grow(land, 25), -25).filter(p => area(p) > 0);
  out.outline = land; out.road = roads; const parts = minus(land, roads.concat(out.yards.filter(y => !y.whole).map(y => y.p)));
  const outer = parts.filter(p => area(p) > 0), segs = segments(out).filter(g => !g.out);
  outer.forEach((p, i) => {
    const raw = p; p = tidy(p); if (p.length < 3) return; const A = area(p), b = { p, raw, id: 'b' + i, A };
    if (out.yards.some(y => y.whole && inside(p, y.c))) { b.kind = 'yard'; const y = out.yards.find(y => y.whole && inside(p, y.c)); y.p = p; }
    else if (out.greenLine && out.greenLine.slice(2, -2).some(q => inside(p, q))) b.kind = 'green'; else if (A < o.minBlock) b.kind = 'left';
    b.edge = p.map((a, k) => { const c = p[(k + 1) % p.length], m = mix(a, c, .5); const d = Math.min(...segs.map(g => len(sub(near(m, g.a, g.b), m)) - g.w / 2)); return d < 2.2 || out.squares.some(q => q.p.some((z, j) => len(sub(near(m, z, q.p[(j + 1) % q.p.length]), m)) < .5)); });
    b.main = p.map((a, k) => { const m = mix(a, p[(k + 1) % p.length], .5); let best = null, bd = 1e9; segs.forEach(g => { const d = len(sub(near(m, g.a, g.b), m)) - g.w / 2; if (d < bd) { bd = d; best = g; } }); return bd > 2.2 || !!(best && out.streets[best.k].main); });
    out.blocks.push(b);
  });
}
function tidy(p, d = 1.6, e = .45) { let r = []; for (const q of p) if (!r.length || len(sub(q, r[r.length - 1])) > d) r.push(q); while (r.length > 2 && len(sub(r[0], r[r.length - 1])) <= d) r.pop(); for (let pass = 0; pass < 3; pass++) r = r.filter((q, i) => { const a = r[(i + r.length - 1) % r.length], b = r[(i + 1) % r.length]; return i % 2 === pass % 2 || len(sub(near(q, a, b), q)) > e; }); return r; }

// ---------- Lots: series along the street ----------
function lotsOf(b, o, out) {
  const P = b.p, n = P.length, R = (...k) => rnd(o.seed, 'lot', b.id, ...k), S = P.map((a, i) => { const c = P[(i + 1) % n]; return { a, b: c, u: unit(sub(c, a)), L: len(sub(c, a)), f: b.edge[i], main: b.main[i] }; });
  // corners: the boundary turns by more than about 40 degrees within 9 m
  const corner = P.map((q, i) => { let x = 0, j = i, L = 0; const v = S[(i + n - 1) % n]; do { x = Math.max(x, 1 - dot(v.u, S[j].u)); L += S[j].L; j = (j + 1) % n; } while (L < 7); return S[i].f && v.f && x > .24 && cross(v.u, S[i].u) > -.2; }); corner.forEach((c, i) => { if (c && corner[(i + n - 1) % n] && S[(i + n - 1) % n].L < 9) corner[i] = false; });
  // sides: stretches of street front between corners
  const starts = P.map((_, i) => i).filter(i => S[i].f && (corner[i] || !S[(i + n - 1) % n].f)); if (!starts.length) { if (!S.some(s => s.f)) return; starts.push(S.reduce((m, s, i) => s.L > S[m].L ? i : m, 0)); }
  const sides = starts.map(i => { const e = [], c0 = corner[i]; let j = i; do { e.push(S[j]); j = (j + 1) % n; } while (S[j].f && !corner[j] && j !== i); return { e, L: e.reduce((t, s) => t + s.L, 0), c0, c1: S[j].f && corner[j], from: i, to: j }; });
  const at = (s, x) => { for (const e of s.e) { if (x <= e.L + 1e-6 || e === s.e[s.e.length - 1]) return add(e.a, e.u, Math.min(x, e.L)); x -= e.L; } }, mainShare = s => s.e.reduce((t, e) => t + (e.main ? e.L : 0), 0) / s.L;
  const lots = []; sides.forEach((s, si) => { s.id = si; s.main = mainShare(s) > .5; const cw = s.main ? o.cornerMain : o.cornerSide; s.x0 = s.c0 ? Math.min(cw, s.L * .5) : 0; s.x1 = s.c1 ? Math.min(cw, s.L * .5) : 0; });
  sides.forEach((s, si) => { // the corner Lot at the end of this side and the start of the next
    if (!s.c1) return; const t = sides.find(z => z.from === s.to); if (!t) return; lots.push({ corner: true, main: s.main || t.main, kind: o.town ? 'house' : (s.x1 + t.x0 > 36 && (s.main || t.main) ? 'farm' : 'cottage'), parts: [[s, s.L - s.x1, s.L], [t, 0, t.x0]] }); });
  sides.forEach((s, si) => { const free = s.L - s.x0 - s.x1; if (free < o.minLot) { if (free > .5) { const l = lots.find(l => l.corner && l.parts[0][0] === s) || lots.find(l => l.corner && l.parts[1][0] === s); if (l) { const k = l.parts.findIndex(p => p[0] === s); l.parts[k] = k ? [s, 0, l.parts[k][2] + free] : [s, s.L - s.x1 - free, s.L]; } } return; }
    const list = []; let sum = 0, k = 0; while (sum < free && k < 200) { const m = add(at(s, Math.min(s.L, s.x0 + sum + 8)), [0, 0]), z = o.series(o, R, si, k, { main: s.main, r: len(sub(m, out.centre)), prev: list[k - 1], left: free - sum }); list.push(z); sum += z.w; k++; }
    if (list.length > 1 && sum - free > list[list.length - 1].w * .5) sum -= list.pop().w; const f = free / sum; let x = s.x0; for (const z of list) { lots.push({ ...z, main: s.main, parts: [[s, x, x + z.w * f]] }); x += z.w * f; } });
  // every piece of land goes to the Lot whose street front is nearest: a Voronoi diagram of points along the fronts
  const pts = []; lots.forEach((l, i) => l.parts.forEach(([s, x0, x1], pi) => { const L = x1 - x0, e = Math.min(.5, L / 4), m = Math.max(1, Math.round((L - 2 * e) / o.sample)); for (let k = 0; k <= m; k++) { const x = x0 + e + (L - 2 * e) * k / m; pts.push({ q: at(s, x), i }); } }));
  const cells = lots.map(() => []), M = o.lotD + 8;
  pts.forEach(p => { let c = [[-M, -M], [M, -M], [M, M], [-M, M]].map(z => add(p.q, z)); const others = pts.filter(z => z !== p).map(z => ({ z, d: len(sub(z.q, p.q)) })).sort((a, b) => a.d - b.d); let r = Math.SQRT2 * M; for (const { z, d } of others) { if (d / 2 > r) break; if (d < .01) continue; c = half(c, mix(p.q, z.q, .5), sub(p.q, z.q)); if (c.length < 3) break; r = Math.max(...c.map(v => len(sub(v, p.q)))); } if (c.length > 2) cells[p.i].push(c); });
  lots.forEach((l, i) => {
    if (!cells[i].length) return; const [s, x0, x1] = l.parts[0], A = at(s, x0), B = at(s, x1), u = unit(sub(B, A)), nn = left(u); l.a = A; l.u = u; l.n = nn; l.w = len(sub(B, A)); if (l.corner) { const [t, y0, y1] = l.parts[1]; l.t = { a: at(t, y0), u: unit(sub(at(t, y1), at(t, y0))), w: y1 - y0 }; l.t.n = left(l.t.u); }
    let q = grow(grow(cells[i], .03), -.03); const D = l.kind === 'farm' ? o.lotD : l.d || o.cottageD || o.lotD, lim = box(A, u, -M, M, -6, D); q = minus(and(and(q, [b.raw]), [lim]), out.yards.map(y => y.p));
    // the last Lot of a row ends at a right angle to the street
    if (!l.corner) { if (x0 < .01 && !s.c0) q = and(q, [box(A, u, 0, 2 * M, -9, 2 * M)]); if (x1 > s.L - .01 && !s.c1) q = and(q, [box(B, u, -2 * M, 0, -9, 2 * M)]); }
    const m = add(l.corner ? P[s.to] : mix(A, B, .5), [0, 0]); q = q.filter(z => area(z) > 12).sort((a, b) => dist(a, m) - dist(b, m)); if (!q.length || dist(q[0], m) > 4) return; l.p = tidy(q[0], .25, .04); l.id = `${b.id}/${i}`; if (l.p.length > 2) { l.block = b; out.lots.push(l); }
  });
}
const dist = (p, q) => inside(p, q) ? 0 : Math.min(...p.map((a, i) => len(sub(near(q, a, p[(i + 1) % p.length]), q))));

// which Lot comes next in the row
const SERIES = {
  village(o, R, si, k, c) { // farms on the Main Streets and near the centre, cottages at the ends and on the lanes
    const f = c.main ? o.farmsMain * (c.r < o.farmR ? 1 : .35) : o.farmsLane, farm = R('kind', si, k) < f && c.left > 22; const v = 1 + (R('w', si, k) - .5) * 2 * o.lotVary;
    return farm ? { kind: 'farm', w: o.farmW * v } : { kind: 'cottage', w: o.cottageW * v, d: o.cottageD * (.85 + .3 * R('d', si, k)) }; },
  town(o, R, si, k, c) { const wide = R('wide', si, k) < (c.main ? o.wideShare * 1.5 : o.wideShare * .6), v = 1 + (R('w', si, k) - .5) * 2 * o.lotVary; return { kind: wide ? 'wide' : 'house', w: (wide ? 14 : c.main ? o.lotW * 1.08 : o.lotW * .94) * v }; },
};

// ---------- Placement ----------
function place(l, o, out) {
  const R = (...k) => rnd(o.seed, 'pl', l.id, ...k), W = (x, y) => add(add(l.a, l.u, x), l.n, y), rect = (x0, x1, y0, y1) => [W(x0, y0), W(x1, y0), W(x1, y1), W(x0, y1)];
  const share = r => { const a = and([r], [l.p]); return a.reduce((t, p) => t + Math.abs(area(p)), 0) / Math.abs(area(r)); };
  const put = (r, k, ridge, x = {}) => { out.buildings.push({ r: [r], k, ridge, lot: l.id, main: k === 'front', ...x }); return r; }, mine = [];
  // a building only stands where it fits on its own Lot and keeps clear of the others
  const free = r => share(r) > .997 && mine.every(m => and([r], [m]).reduce((t, p) => t + Math.abs(area(p)), 0) < .5);
  const set = (k, x0, x1, y0, y1, across) => { const r = rect(x0, x1, y0, y1); if (x1 - x0 < 2 || y1 - y0 < 2 || !free(r)) return false; mine.push(r); put(r, k, across ? [W(x0, (y0 + y1) / 2), W(x1, (y0 + y1) / 2)] : [W((x0 + x1) / 2, y0), W((x0 + x1) / 2, y1)]); return true; };
  const tries = (f, list) => list.some(f), F = o.gable, gableOn = R('gable') < F;
  if (o.town) return townHouse(l, o, out, { R, W, rect, share, set, mine, put, tries, gableOn });
  const w = l.w, flip = R('flip') < .5, X = (a, b) => flip ? [w - b, w - a] : [a, b], s = (k, a, b, y0, y1, ac) => { const [p, q] = X(a, b); return set(k, p, q, y0, y1, ac); }, y = .4 + 1.6 * R('front');
  if (l.kind === 'farm') {
    const big = .9 + .25 * R('big'), hw = 8.2 * big, hl = (15 + 4 * R('hl')) * big, m = .6 + .6 * R('m'); let house = false;
    if (gableOn) house = tries(k => tries(d => s('front', m + d, m + d + hw * k, y, y + hl * k), [0, 1.5, 3, 5]), [1, .9, .8, .68]); if (!house) house = tries(k => tries(d => s('front', m + d, m + d + hl * k, y, y + hw * k, true), [0, 2, 4, 6]), [1, .9, .8, .68, .55]);
    if (!house) return cottage(l, o, out, { R, s, w, y, tries });
    const kind = o.yards(R('yard')), len3 = 13 + 5 * R('st'), sw = 6.5 + 1.5 * R('sw'); let gate = false;
    const barnY = y + hl + 5 + 6 * R('by');
    const barn = () => tries(k => tries(yy => s('rear', .8 + (1 - k) * w * .5, .8 + (w - 1.6) * k + (1 - k) * w * .5, yy, yy + 9 + 2.5 * R('bd'), true), [barnY, barnY - 3, barnY - 6, barnY + 4]), [1, .88, .76, .62, .5]);
    if ((kind === 'three' || kind === 'four') && R('joined') < o.joined) { // one building round three sides of the yard
      const h = mine[0].map(q => dot(sub(q, l.a), l.n)), hy = Math.max(...h), x0 = m + .01; let done = tries(k => tries(e => s('rear', x0 + e, w - m - (1 - k) * w, hy + .02, hy + 9.5, true), [0, 1.5, 3]), [1, .9, .8, .7, .6]);
      if (done) { const bx = mine[1].map(q => dot(sub(q, l.a), l.u)), far = flip ? w - Math.min(...bx) : Math.max(...bx); tries(k => s('wing', far - sw, far, hy - (hy - y) * k, hy), [1, .85, .7, .5, .35]); } else barn(); gate = true; }
    else if (kind === 'three' || kind === 'four') { barn(); tries(k => tries(d => s('wing', w - m - d - sw, w - m - d, y + (R('sy') < .5 ? 0 : 3), y + 3 + len3 * k), [0, 1.5, 3, 5]), [1, .85, .7, .5]); if (kind === 'four' && w > 30) s('wing', m + hw + 1, w - m - sw - 5, y, y + 6, true); gate = true; }
    else if (kind === 'hook') { barn(); gate = true; }
    else { tries(d => s('rear', w - m - 9.5 - d, w - m - d, y + 9 + 8 * R('lx'), y + 25 + 8 * R('ly')), [0, 2, 5, 8]); tries(d => s('wing', m + 1 + d, m + d + 13, y + hl + 7, y + hl + 13, true), [0, 3]); }
    if (gate) out.walls.push([W(.3, y + .3), W(w - .3, y + .3)]);
    if (R('coop') < .6) s('shed', m + 2 + 6 * R('cx'), m + 7 + 6 * R('cx'), barnY + 15, barnY + 19, true);
    orchard(l, o, out, R, barnY + 16);
  } else cottage(l, o, out, { R, s, w, y, tries, gableOn });
}
function cottage(l, o, out, c) {
  const { R, s, w, y, tries, gableOn } = c, a = 9 + 3.5 * R('cl'), b = 6.6 + 1.4 * R('cw'), m = .6 + 1.2 * R('m'); const G = k => tries(d => s('front', m + d, m + d + b * k, y, y + a * k), [0, 1.5, 3, 5]), E = k => tries(d => s('front', m + d, m + d + a * k, y, y + b * k, true), [0, 1.5, 3, 5]);
  const ok = tries(k => gableOn ? G(k) || E(k) : E(k) || G(k), [1, .9, .8, .7]); if (!ok) { out.empty++; return orchard(l, o, out, R, 2); }
  if (R('sh') < o.sheds) { const q = 5 + 4 * R('s1'), t = 4.5 + 2 * R('s2'), yy = y + a + 2 + 6 * R('sy'); tries(k => tries(z => s('shed', w - m - q * k, w - m, z, z + t * k, true), [yy, yy + 3, y + 1]), [1, .8]); }
  orchard(l, o, out, R, y + a + 10);
}
function orchard(l, o, out, R, from) { const n = Math.min(26, Math.round(Math.abs(area(l.p)) / 170)); for (let i = 0; i < n; i++) { const q = add(add(l.a, l.u, l.w * (R('tx', i) * 1.5 - .25)), l.n, from + 60 * R('ty', i)); if (inside(l.p, q)) out.trees.push([...q, 1.6 + 1.2 * R('tr', i)]); } }
function townHouse(l, o, out, c) {
  const { R, W, rect, put, mine } = c, w = l.w, gap = R('gap') < o.gapShare ? o.gapW * (.5 + R('gw')) : 0, wide = l.kind === 'wide';
  const deep = Math.max(0, ...l.p.map(q => dot(sub(q, l.a), l.n))), full = Math.abs(area(l.p)), D = Math.min(deep, (wide ? 11 : o.houseD) * (.76 + .5 * R('hd')));
  const trim = q => and([tidy(q, .4, .06)], minus([l.p], out.road)).sort((a, b) => area(b) - area(a))[0] || q; // smoothing must not push a wall over the edge of the Lot
  if (!l.corner && R('open') < o.open) { out.walls.push([W(0, .3), W(w, .3)]); out.empty++; if (deep > 12) { const g = and([rect(.5, w - .5, deep - 8, deep - 1)], [l.p])[0]; if (g && area(g) > 20) put(tidy(g, .4, .06), 'rear', null); } return; }
  const back = R('set') < .3 ? 0 : 1.1 * R('set2'), cut = (r, min = 14) => { let q = and([r], [l.p]); if (gap) q = q.flatMap(z => and([z], grow([l.p], -gap / 2))); q = q.filter(z => area(z) > min).sort((a, b) => area(b) - area(a)); return q.length ? trim(q[0]) : null; };
  if (l.corner) { const far = 11.5 + 2 * R('cf'), body = and([rect(w - far, w + 30, -3, o.houseD * (.85 + .2 * R('hd')))], [l.p]).sort((a, b) => area(b) - area(a))[0]; if (!body || area(body) < 20) { out.empty++; return; } let q = body; const m = add(W(w, 0), [0, 0]);
    for (let k = 17; Math.abs(area(q)) > 165 && k > 9; k--) { const z = and([body], [disc(m, k, 4).length ? box(m, unit(sub(mean(body), m)), -30, k, -40, 40) : body])[0]; if (z) q = z; } put(trim(q), 'front', null); return; }
  const rest = deep - D, f = cut(rect(-3, w + 3, back < .3 ? -3 : back, rest < 4 ? deep + 1 : D), 16); if (!f || w < 3) { out.empty++; return; }
  put(f, 'front', c.gableOn && !wide ? [W(w / 2, 0), W(w / 2, Math.min(D, deep))] : [W(0, D / 2), W(w, D / 2)]);
  if (rest < 6) return; const side = R('side') < .5, ww = Math.min(w * .5, 4.2 + R('ww')), L = Math.min(rest - 1, 4 + 7 * R('wl'));
  if (R('wing') < o.wings) { const g = cut(side ? rect(-1, ww, D - .02, D + L) : rect(w - ww, w + 1, D - .02, D + L), 10); if (g) put(g, 'wing', null); }
  if (rest > L + 9 && R('back') < o.rears) { const y = deep - 6.5 - 2 * R('bd'), g = cut(rect(-1, w + 1, Math.max(D + L + 3, y), deep + 1), 18); if (g) put(g, 'rear', null); }
}

// ---------- the centre ----------
function centrePieces(o, out) {
  const church = (c, u, k, room) => { if (room) { const p = grow([room], -1.5); while (k > .55 && minus([box(c, u, -11.5 * k, 14.5 * k, -5.8 * k, 5.8 * k)], p).length) k -= .05; } const n = left(u), L = 23 * k, B = 11.5 * k, nave = box(c, u, -L * .5 + 7 * k, L * .5 - 5 * k, -B / 2, B / 2), choir = [add(add(c, u, L * .5 - 6 * k), n, -B * .36), add(add(c, u, L * .5), n, -B * .3), add(add(c, u, L * .5 + 3 * k), n, 0), add(add(c, u, L * .5), n, B * .3), add(add(c, u, L * .5 - 6 * k), n, B * .36)], tower = box(c, u, -L * .5, -L * .5 + 7.3 * k, -3.6 * k, 3.6 * k); const r = or([nave, choir, tower]); out.buildings.push({ r: [r[0]], k: 'public', main: true, church: true }); };
  for (const y of out.yards) { church(y.c, y.u || [1, 0], y.town ? 1.9 : o.target >= 100 ? 1.3 : 1, y.p); for (let i = 0; i < 9; i++) { const a = i * .7, q = add(y.c, [Math.cos(a) * 19, Math.sin(a) * 15]); if (inside(grow([y.p], -2.5)[0] || [], q) && !out.buildings.some(b => dist(b.r[0], q) < 3)) out.trees.push([...q, 2.6]); } }
  if (out.greenLine) { const b = out.blocks.filter(b => b.kind === 'green').sort((a, c) => c.A - a.A)[0]; if (b) { const m = out.greenLine, i = m.indexOf(out.centre), u = unit(sub(m[i + 1], m[i - 1])), c = m[i], v = dot(u, [1, 0]) < 0 ? [-u[0], -u[1]] : u; church(c, v, 1); out.yards.push({ p: and([Array.from({ length: 12 }, (_, k) => add(add(c, v, Math.cos(k * Math.PI / 6) * 21), left(v), Math.sin(k * Math.PI / 6) * 13))], [grow([b.p], -2)[0]])[0] || [], c });
    const q = m[Math.min(m.length - 3, i + 3)], w = unit(sub(m[Math.min(m.length - 2, i + 4)], q)); const pond = and([Array.from({ length: 12 }, (_, k) => add(add(q, w, Math.cos(k * Math.PI / 6) * (13 + 3 * rnd(o.seed, 'po', k))), left(w), Math.sin(k * Math.PI / 6) * (7 + 2 * rnd(o.seed, 'pq', k))))], [grow([b.p], -3)[0]]); pond.forEach(p => out.water.push(p));
    const z = m[Math.max(2, i - 3)], s = unit(sub(m[Math.max(2, i - 3) + 1], z)), sm = box(z, s, -5, 5, -3.5, 3.5); if (and([sm], [b.p]).reduce((t, p) => t + area(p), 0) > 69 && !out.buildings.some(x => and([sm], x.r).length)) out.buildings.push({ r: [sm], k: 'front', main: true, ridge: [add(z, s, -5), add(z, s, 5)] });
    const L = lengthOf(m); for (let t = 20; t < L - 20; t += 11) { const a = along(m, t); for (const k of [-1, 1]) { const e = add(a.q, left(a.u), k * (rnd(o.seed, 'gt', t, k) * o.greenW * .42)); if (rnd(o.seed, 'gq', t, k) < .7 && inside(grow([b.p], -3)[0] || [], e) && !out.buildings.some(x => dist(x.r[0], e) < 4) && !out.water.some(x => dist(x, e) < 3)) out.trees.push([...e, 2.8]); } } } }
  if (out.townhall && out.squares[0]) { const s = out.squares[0].p, m = mean(s); const span = v => { const z = s.map(q => dot(q, v)); return Math.max(...z) - Math.min(...z); }, u = s.map((a, i) => unit(sub(s[(i + 1) % s.length], a))).reduce((a, b) => span(b) > span(a) ? b : a), c = add(m, u, -Math.min(14, o.marketL * .28)), r = box(c, left(u), -6, 6, -4.5, 4.5); if (and([r], [grow([s], -1)[0]]).reduce((t, p) => t + area(p), 0) > 104) out.buildings.push({ r: [r], k: 'public', main: true }); }
}

// ---------- everything ----------
const YARDS = { mixed: t => t < .45 ? 'three' : t < .78 ? 'hook' : t < .86 ? 'four' : 'loose', closed: t => t < .7 ? 'three' : t < .85 ? 'four' : 'hook', loose: t => t < .75 ? 'loose' : 'hook' };
const BASE = { seed: 1, bend: 1, uneven: .35, main: 13, lane: 8, alley: 0, sample: 4, snap: 20, deadEnds: .5, maxStreets: 60, guide: 0, reach: 0, junction: 60, gapStreets: 60, arm: 45, greenL: 290, greenW: 46, roadL: 300, arms: 4, churchOff: 38, fieldLane: true,
  farmW: 32, cottageW: 16, cottageD: 34, lotD: 62, depthOut: 62, lotVary: .2, minLot: 9, cornerMain: 20, cornerSide: 15, farmsMain: .75, farmsLane: .12, farmR: 170, sheds: .6, gable: .85, yards: 'mixed', series: 'village', minBlock: 260,
  marketL: 48, marketW: 29, lotW: 7.8, houseD: 11.5, wideShare: .1, gapShare: .35, gapW: .9, wings: .6, rears: .55, open: .04, stagger: 0, ring: 0, attempts: 5, joined: .6, link: 0, townL: 230, armGap: 50, spArms: 4, cross: 62, rows: 4, rowGap: 38 };
// The number of Main Buildings is a target: try the streets at several sizes and take the one with the right length of street front
const start = o => { const out = { streets: [], squares: [], yards: [], blocks: [], lots: [], buildings: [], trees: [], walls: [], water: [], empty: 0, centre: [0, 0] }; FORMS[o.form](o, out); if (o.reach && o.grow !== false) { growth(o, out); if (o.link) linkEnds(o, out); } return out; };
const scaled = (o, f) => ({ ...o, reach: o.reach * f, townL: o.townL * f, greenL: o.greenL * f, roadL: o.roadL * f });
function generate(opt) {
  const o = { ...BASE, ...opt }; o.yards = YARDS[o.yards]; o.series = SERIES[o.series]; if (!o.target) return build(o);
  const front = f => 2 * start(scaled(o, f)).streets.reduce((t, s) => t + (s.out ? 0 : lengthOf(s.p)), 0), F = []; for (let f = .7; f < 1.5; f += .08) F.push([f, front(f)]);
  const pick = L => F.reduce((a, b) => Math.abs(b[1] - L) < Math.abs(a[1] - L) ? b : a); let z = pick(o.target * (o.town ? 9 : 19)), best = null;
  if (o.reach && o.grow !== false && !o.ring) { // lanes grow from the centre outwards until there is enough street front
    let L = o.target * 19 / 2; for (let i = 0; i < 4; i++) { const f = (F.find(x => x[1] > 2.3 * L) || F[F.length - 1])[0], p = build({ ...scaled(o, f), enough: L }), off = Math.abs(p.stats.main - o.target); if (!best || off < best.off) best = { p, off, f }; if (off < o.target * .05) break; L *= o.target / p.stats.main; }
    for (const k of [.9, 1.1, .8, 1.2, .7, 1.35, .6, 1.5]) { if (best.off < o.target * .08) break; const p = build({ ...scaled(o, best.f * k), enough: o.target * 19 / 2 * k }), off = Math.abs(p.stats.main - o.target); if (off < best.off) best = { p, off, f: best.f }; } return best.p; }
  for (let i = 0; i < 4; i++) { const p = build(scaled(o, z[0])), off = Math.abs(p.stats.main - o.target); if (!best || off < best.off) best = { p, off }; const n = pick(o.target * z[1] / p.stats.main); if (n === z) break; z = n; }
  for (const k of [0, .04, -.04, .08, -.08, .12, -.12, .16, -.16, .22, -.22]) { if (best.off < o.target * .08) break; const p = build(scaled(o, z[0] + k)), off = Math.abs(p.stats.main - o.target); if (off < best.off) best = { p, off }; }
  return best.p;
}
function build(o) {
  const out = start(o); blocksOf(o, out);
  for (const b of out.blocks) if (!b.kind) lotsOf(b, o, out);
  for (const l of out.lots) place(l, o, out); centrePieces(o, out);
  const built = out.buildings.reduce((t, b) => t + Math.abs(area(b.r[0])), 0), land = out.outline.reduce((t, p) => t + area(p), 0), lots = out.lots.reduce((t, l) => t + area(l.p), 0);
  out.stats = { main: out.buildings.filter(b => b.main).length, farms: out.lots.filter(l => l.kind === 'farm').length, blocks: out.blocks.filter(b => !b.kind).length, ha: land / 1e4, cover: built / land, lotCover: built / lots, empty: out.empty, perHa: 0 }; out.stats.perHa = out.stats.main / out.stats.ha;
  return out;
}
root.CityPre = { generate, BASE, area, rnd, and, or, minus, grow, inside, near, segments, body, tidy, C, toC, fromC, K };
if (typeof module !== 'undefined') module.exports = root.CityPre;
})(typeof window !== 'undefined' ? window : globalThis);
