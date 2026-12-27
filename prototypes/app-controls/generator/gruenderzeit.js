// PROTOTYPE, throwaway. Copied from prototype/gruenderzeit-plan. New: streets that continue older ones (o.snap) and Block sides without a street (b.blind).
// Gründerzeit plan: Streets -> Blocks -> Lots -> Placement, all in metres.
(function (root) {
const C = root.ClipperLib || require('./clipper.js'), K = 1000;
// ---------- helpers ----------
function rnd(seed, ...key) { let h = 2166136261 ^ seed; for (const ch of key.join('|')) { h ^= ch.charCodeAt(0); h = Math.imul(h, 16777619); } h ^= h >>> 15; h = Math.imul(h, 2246822507); h ^= h >>> 13; h = Math.imul(h, 3266489909); h ^= h >>> 16; return (h >>> 0) / 4294967296; }
const sub = (a, b) => [a[0] - b[0], a[1] - b[1]], dot = (a, b) => a[0] * b[0] + a[1] * b[1], len = a => Math.hypot(a[0], a[1]);
const unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; }, left = a => [-a[1], a[0]];
const area = p => { let a = 0; p.forEach((q, i) => { const r = p[(i + 1) % p.length]; a += q[0] * r[1] - r[0] * q[1]; }); return a / 2; };
const centre = p => { let x = 0, y = 0, a = 0; p.forEach((q, i) => { const r = p[(i + 1) % p.length], k = q[0] * r[1] - r[0] * q[1]; a += k; x += (q[0] + r[0]) * k; y += (q[1] + r[1]) * k; }); return [x / (3 * a), y / (3 * a)]; };
// keep the side of the line through o where (p-o).n >= 0
function half(p, o, n) { const r = []; for (let i = 0; i < p.length; i++) { const a = p[i], b = p[(i + 1) % p.length], da = dot(sub(a, o), n), db = dot(sub(b, o), n); if (da >= 0) r.push(a); if (da * db < 0) { const t = da / (da - db); r.push([a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t]); } } return r; }
function clean(p, d = 5) { const r = []; for (const q of p) if (!r.length || len(sub(q, r[r.length - 1])) > d) r.push(q); while (r.length > 2 && len(sub(r[0], r[r.length - 1])) <= d) r.pop(); return r.filter((q, i) => { const a = r[(i + r.length - 1) % r.length], b = r[(i + 1) % r.length], u = unit(sub(q, a)), v = unit(sub(b, q)); return Math.abs(u[0] * v[1] - u[1] * v[0]) > 0.02; }); }
const range = (p, n) => { const v = p.map(q => dot(q, n)); return [Math.min(...v), Math.max(...v)]; };
const toC = p => p.map(q => ({ X: Math.round(q[0] * K), Y: Math.round(q[1] * K) })), fromC = p => p.map(q => [q.X / K, q.Y / K]);
function bool(op, A, B) { const c = new C.Clipper(), out = new C.Paths(); c.AddPaths(A.map(toC), C.PolyType.ptSubject, true); if (B.length) c.AddPaths(B.map(toC), C.PolyType.ptClip, true); c.Execute(C.ClipType[op], out, C.PolyFillType.pftNonZero, C.PolyFillType.pftNonZero); return out.map(fromC); }
const and = (a, b) => bool('ctIntersection', a, b), minus = (a, b) => bool('ctDifference', a, b), or = a => bool('ctUnion', a, []);
const areaOf = rs => Math.abs(rs.reduce((s, r) => s + area(r), 0));
const inside = (p, q) => { let c = false; for (let i = 0, j = p.length - 1; i < p.length; j = i++) if ((p[i][1] > q[1]) !== (p[j][1] > q[1]) && q[0] < (p[j][0] - p[i][0]) * (q[1] - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0]) c = !c; return c; };
const segDist = (q, a, b) => { const d = sub(b, a), t = Math.max(0, Math.min(1, dot(sub(q, a), d) / dot(d, d))); return len(sub(q, [a[0] + d[0] * t, a[1] + d[1] * t])); };

// ---------- Streets ----------
function gridCell(cell, u, o, out, key) { // cuts one convex cell into Blocks with rows along u
  const R = (...k) => rnd(o.seed, 'st', key, ...k), v = left(u), widths = [o.street, o.street, o.street, o.wide];
  const cut = (span, size, k) => { const n = Math.max(1, Math.round((span[1] - span[0] + o.street) / (size + o.street))), step = (span[1] - span[0]) / n; return Array.from({ length: n - 1 }, (_, i) => ({ at: span[0] + step * (i + 1) + (R(k, i) - .5) * step * .22 * o.vary, w: widths[Math.floor(R(k, 'w', i) * 4)] })); };
  const ok = (p, d) => p.length > 2 && Math.abs(area(p)) > 2600 && (() => { const r = range(p, d), q = range(p, left(d)); return r[1] - r[0] > 38 && Math.abs(area(p)) / (q[1] - q[0]) > 34; })();
  const slice = (poly, lines, n, used) => { let rest = poly; const parts = []; for (const l of lines) { const a = half(rest, [n[0] * (l.at - l.w / 2), n[1] * (l.at - l.w / 2)], [-n[0], -n[1]]), b = half(rest, [n[0] * (l.at + l.w / 2), n[1] * (l.at + l.w / 2)], n); if (!ok(a, n) || !ok(b, n)) continue; parts.push(a); used(l, rest); rest = b; } parts.push(rest); return parts; };
  const street = (n) => (l, poly) => { const d = left(n), r = range(half(half(poly, [n[0] * (l.at - 1), n[1] * (l.at - 1)], n), [n[0] * (l.at + 1), n[1] * (l.at + 1)], [-n[0], -n[1]]), d), P = t => [n[0] * l.at + d[0] * t, n[1] * l.at + d[1] * t]; out.streets.push({ p: [P(r[0]), P(r[1])], w: l.w }); };
  const snap = (lines, n, size) => lines.map(l => { let b = null, bd = size * .36; for (const z of o.snap || []) if (Math.abs(dot(z.d, n)) < .42) { const d = Math.abs(dot(z.q, n) - l.at); if (d < bd) { bd = d; b = z; } } return b ? { at: dot(b.q, n), w: Math.max(l.w, Math.min(o.wide, b.w || 0)), old: true } : l; }).filter((l, i, a) => !i || l.at - a[i - 1].at > size * .4);
  const cols = snap(cut(range(cell, u), o.blockL, 'c'), u, o.blockL);
  slice(cell, snap(cut(range(cell, v), o.blockD, 'r'), v, o.blockD), v, street(v)).forEach((row, i) => {
    let last = false; const mine = cols.filter((l, k) => { last = cols.length > 2 && !l.old && !last && R('skip', i, k) < .13 * o.vary; return !last; }).map((l, k) => !l.old && R('shift', i) < .25 * o.vary ? { at: l.at + (R('by', i, k) - .5) * o.blockL * .5, w: o.street } : l);
    slice(row, mine, u, street(u)).forEach(b => out.blocks.push({ p: clean(b), id: `${key}.${i}.${out.blocks.length}` }));
  });
}
function streets(o, out) {
  const R = (...k) => rnd(o.seed, 'out', ...k), h = o.size / 2, j = k => (R(k) - .5) * h * .3;
  const outline = [[-h + j(1), -h + j(2)], [h + j(3), -h + j(4)], [h + j(5), h + j(6)], [-h + j(7), h + j(8)]];
  out.outline = outline;
  outline.forEach((p, i) => out.streets.push({ p: [p, outline[(i + 1) % 4]], w: o.main, edge: true }));
  const inset = (p, d) => { let r = p; p.forEach((a, i) => { const u = unit(sub(p[(i + 1) % p.length], a)), n = left(u); r = half(r, [a[0] + n[0] * d, a[1] + n[1] * d], n); }); return r; };
  const land = inset(outline, o.main / 2);
  if (o.streets === 'grid') return gridCell(land, unit(sub(outline[1], outline[0])), o, out, 'g');
  // rays from one point: old Main Streets, or avenues that meet at a star-shaped square
  const star = o.streets === 'star', hub = star ? [(R('hx') - .5) * h * .3, (R('hy') - .5) * h * .3] : [(R('hx') - .5) * h * .5, -h * (.45 + .3 * R('hy'))];
  const base = Math.atan2(outline[1][1] - outline[0][1], outline[1][0] - outline[0][0]), A = star ? [0, .25, .5, .75, 1, 1.5].map(t => base + t * Math.PI) : [.04, .36 + .1 * R('a'), .7 + .1 * R('b'), 1.03, 1.5].map(t => base + t * Math.PI);
  A.forEach((a, i) => {
    const d = [Math.cos(a), Math.sin(a)], b = A[(i + 1) % A.length] + (i + 1 === A.length ? 2 * Math.PI : 0), e = [Math.cos(b), Math.sin(b)], n = left(d), m = [e[1], -e[0]];
    out.streets.push({ p: [hub, [hub[0] + d[0] * 900, hub[1] + d[1] * 900]], w: o.main, ray: true });
    let c = half(half(land, [hub[0] + n[0] * o.main / 2, hub[1] + n[1] * o.main / 2], n), [hub[0] + m[0] * o.main / 2, hub[1] + m[1] * o.main / 2], m);
    if (star) { const q = unit([d[0] + e[0], d[1] + e[1]]); c = half(c, [hub[0] + q[0] * 48, hub[1] + q[1] * 48], q); }
    if (c.length > 2 && Math.abs(area(c)) > 1500) gridCell(c, star ? [Math.cos(base), Math.sin(base)] : d, o, out, 'ray' + i);
  });
  if (star) out.star = hub;
  // shorten rays to the outline
  for (const s of out.streets) if (s.ray) { let t = 900; while (t > 0 && !inside(outline, [hub[0] + (s.p[1][0] - hub[0]) * t / 900, hub[1] + (s.p[1][1] - hub[1]) * t / 900])) t -= 5; s.p[1] = [hub[0] + (s.p[1][0] - hub[0]) * t / 900, hub[1] + (s.p[1][1] - hub[1]) * t / 900]; }
}

// ---------- Lots ----------
function lotsOf(block, o) {
  const P = block.p, n = P.length, R = (...k) => rnd(o.seed, 'lot', block.id, ...k), S = P.map((a, i) => { const b = P[(i + 1) % n], u = unit(sub(b, a)); const m = [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2]; return { a, b, u, n: left(u), L: len(sub(b, a)), blind: (block.blind || []).some(z => segDist(m, z[0], z[1]) < .6 && segDist(a, z[0], z[1]) < 1.5) }; });
  const long = S.reduce((a, b) => b.L > a.L ? b : a), W = o.lotW, corner = W * o.cornerW, lots = []; let taken = [];
  S.forEach((s, i) => { // frontage along each side: corner, runs of equal lots, corner
    const p0 = S[(i + n - 1) % n].blind, p1 = S[(i + 1) % n].blind; if (s.blind) { s.c0 = s.c1 = 0; s.cuts = []; return; } let c = Math.min(corner * (1 + (R('c', i) - .5) * .25), s.L / (p0 || p1 ? 1.6 : 2)), mid = s.L - (p0 ? 0 : c) - (p1 ? 0 : c), k = Math.round(mid / W); if (p0 || p1) k = Math.max(1, k); else if (k < 1) { c = s.L / 2; mid = 0; k = 0; }
    const w = []; while (w.length < k) { const run = 1 + Math.floor(R('run', i, w.length) * o.run), f = 1 + (R('w', i, w.length) - .5) * 2 * o.lotVary, id = w.length; for (let q = 0; q < run && w.length < k; q++) w.push([f, id]); }
    const sum = w.reduce((t, x) => t + x[0], 0); s.c0 = p0 ? 0 : c; s.c1 = p1 ? 0 : c; s.cuts = []; let x = s.c0; for (const [f, id] of w) { const wd = f / sum * mid; s.cuts.push([x, wd, id]); x += wd; }
  });
  const at = (s, x) => [s.a[0] + s.u[0] * x, s.a[1] + s.u[1] * x];
  // every lot first reserves its own frontage, 16 m deep, so that no other lot can take it
  const strip = (s, x, w) => { let q = half(half(P, at(s, x), s.u), at(s, x + w), [-s.u[0], -s.u[1]]); return half(q, [s.a[0] + s.n[0] * 16, s.a[1] + s.n[1] * 16], [-s.n[0], -s.n[1]]); };
  const todo = [], add = (poly, lot) => { if (poly.length > 2) todo.push([poly, lot, [strip(lot.s, lot.x, lot.w), ...(lot.corner ? [strip(lot.t, 0, lot.tw)] : [])].filter(q => q.length > 2)]); };
  const settle = () => todo.forEach(([poly, lot, own], i) => { const later = todo.slice(i + 1).filter(z => z[1].s !== lot.s || z[1].corner || lot.corner).flatMap(z => z[2]); const keep = later.length ? minus(later, own) : [], block_ = [...taken, ...keep]; const free = block_.length ? minus([poly], block_) : [poly]; let best = null; for (const f of free) if (area(f) > 25) { const m = at(lot.s, lot.x + lot.w / 2), q = [m[0] + lot.s.n[0] * .8, m[1] + lot.s.n[1] * .8]; if (inside(f, q)) best = f; } if (!best) return; lots.push({ ...lot, p: best, id: `${block.id}/${lots.length}` }); taken.push(best); });
  S.forEach((s, i) => { const t = S[(i + 1) % n]; // corner lot lies on side s (its end) and side t (its start)
    if (s.blind || t.blind) return; let q = half(P, at(s, s.L - s.c1), s.u); q = half(q, at(t, t.c0), [-t.u[0], -t.u[1]]); add(q, { s, x: s.L - s.c1, w: s.c1, corner: true, t, tw: t.c0 }); });
  const order = S.map((s, i) => i).sort((a, b) => S[a].L - S[b].L);
  for (const i of order) { const s = S[i], short = n > 3 && Math.abs(dot(s.u, long.u)) < .6;
    for (const [x, w, run] of s.cuts) {
      let q = half(half(P, at(s, x), s.u), at(s, x + w), [-s.u[0], -s.u[1]]); const lim = short ? Math.min(o.lotD, 30) : o.lotD;
      q = half(q, [s.a[0] + s.n[0] * lim, s.a[1] + s.n[1] * lim], [-s.n[0], -s.n[1]]);
      S.forEach((t, k) => { if (k === i || t.blind) return; const adj = k === (i + 1) % n || k === (i + n - 1) % n; if (adj && Math.abs(dot(s.u, t.u)) < .5 && n > 3) return; const b = sub(s.n, t.n), l = len(b); if (l < .2) return; // nearer to s than to t
        const m = dot(s.a, s.n) - dot(t.a, t.n), nn = [-b[0] / l, -b[1] / l], oo = [b[0] / l * m / l, b[1] / l * m / l]; q = half(q, oo, nn); });
      add(q, { s, x, w, run: `${i}.${run}`, side: i, idx: s.cuts.findIndex(z => z[0] === x), n: s.cuts.length });
    } }
  settle();
  return lots;
}

// ---------- Placement ----------
function place(block, lots, o, out) {
  const cut = o.cut, P = block.p, cham = P.map((a, i) => [a, P[(i + P.length - 1) % P.length], P[(i + 1) % P.length]]).reduce((r, [a, b, c]) => { const n = unit([unit(sub(b, a))[0] + unit(sub(c, a))[0], unit(sub(b, a))[1] + unit(sub(c, a))[1]]); const k = cut * cornerCut(a, b, c); return half(r, [a[0] + n[0] * k, a[1] + n[1] * k], n); }, P);
  const put = (polys, k, l, lot) => { for (const p of polys) if (area(p) > 8) out.buildings.push({ r: [p], k, l, lot: lot && lot.id }); };
  for (const lot of lots) {
    const s = lot.s, R = (...k) => rnd(o.seed, 'pl', lot.id, ...k), Rr = (...k) => rnd(o.seed, 'run', block.id, lot.run || lot.id, ...k);
    const W = (x, y) => [s.a[0] + s.u[0] * (lot.x + x) + s.n[0] * y, s.a[1] + s.u[1] * (lot.x + x) + s.n[1] * y], loc = lot.p.map(p => { const d = sub(p, s.a); return [dot(d, s.u) - lot.x, dot(d, s.n)]; });
    const rect = (x0, x1, y0, y1) => and(and([lot.p], [[W(x0, y0), W(x1, y0), W(x1, y1), W(x0, y1)]]), [cham]);
    const ray = x => { let m = 1e9; loc.forEach((a, i) => { const b = loc[(i + 1) % loc.length]; if ((a[0] - x) * (b[0] - x) < 0) { const y = a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0]); if (y > .5 && y < m) m = y; } }); return m === 1e9 ? 0 : m; };
    const depth = (x0, x1) => Math.min(ray(x0 + .3), ray((x0 + x1) / 2 + .01), ray(x1 - .3)), w = lot.w, g = o.garden, F = o.front + (Rr('f') - .5) * 1.2, st = o.storeys;
    if (!lot.corner && R('gap') < o.gaps) continue;
    if (o.kind === 'villa') { villa({ ...lot, blockP: P }, o, out, { R, W, depth, w, rect, put, cham }); continue; }
    // front building: always the same depth, always on the building line
    if (lot.corner) { const t = lot.t, T = (x, y) => [t.a[0] + t.u[0] * x + t.n[0] * y, t.a[1] + t.u[1] * x + t.n[1] * y]; put(and(and([lot.p], or([[W(0, g), W(w + 40, g), W(w + 40, g + F), W(0, g + F)], [T(-40, g), T(lot.tw, g), T(lot.tw, g + F), T(-40, g + F)]])), [insetBy(P, g, cut)]), 'front', st, lot); continue; }
    const first = o.group && (lot.idx % o.group === 0) && lot.idx > 0, last = o.group && (lot.idx % o.group === o.group - 1) && lot.idx < lot.n - 1;
    put(rect(first ? o.gapW / 2 : 0, last ? w - o.gapW / 2 : w, g, g + F), 'front', st, lot);
    const y0 = g + F, avail = depth(0, w) - y0; if (avail < 5) continue;
    rear[o.rear](lot, o, { R, Rr, w, y0, avail, rect, put, depth, st, area: area(lot.p) });
  }
  if (o.rear === 'middle' && o.kind !== 'villa') middleRow(block, o, put);
}
function insetBy(P, g, cut) { let r = P; P.forEach((a, i) => { const n = left(unit(sub(P[(i + 1) % P.length], a))); r = half(r, [a[0] + n[0] * g, a[1] + n[1] * g], n); }); if (r.length > 2) r = clean(r, .05); const Q = r; Q.forEach((a, i) => { const b = Q[(i + Q.length - 1) % Q.length], c = Q[(i + 1) % Q.length], n = unit([unit(sub(b, a))[0] + unit(sub(c, a))[0], unit(sub(b, a))[1] + unit(sub(c, a))[1]]); const k = cut * cornerCut(a, b, c); r = half(r, [a[0] + n[0] * k, a[1] + n[1] * k], n); }); return r; }
const cornerCut = (a, b, c) => { const k = dot(unit(sub(b, a)), unit(sub(c, a))); return k > .75 ? 5 : k > .4 ? 2.5 : 1; };
const rear = {
  // A: every lot rolls its own plan type and knows nothing about its neighbours
  chance(lot, o, c) {
    const { R, w, y0, avail } = c, t = R('type'), ww = o.wingW * (.85 + .4 * R('ww')), L = Math.min(avail - (avail > 14 ? 5 : 0), 5 + R('wl') * o.wingL * 1.3), side = R('side') < .5;
    if (t < .16) return;
    if (t < .7 && w - ww > 5.5) c.put(side ? c.rect(0, ww, y0, y0 + L) : c.rect(w - ww, w, y0, y0 + L), 'wing', c.st, lot);
    if (t > .6 && t < .7 && w - 2 * ww > 6) c.put(side ? c.rect(w - ww, w, y0, y0 + L) : c.rect(0, ww, y0, y0 + L), 'wing', c.st, lot);
    if (t > .5 && avail > L + 14 && R('rear') < o.rearShare * 1.4) { const d = 6 + R('rd') * 6, y = y0 + L + 6 + R('ry') * Math.max(0, avail - L - 6 - d); c.put(c.rect(R('rx') * w * .3, w, y, y + d), 'rear', c.st - 1, lot); }
  },
  // B: neighbours are mirrored, so wings stand back to back and two lots share one courtyard
  pairs(lot, o, c) {
    const { R, Rr, w, y0, avail } = c, onRight = lot.idx % 2 === 0, single = lot.idx === lot.n - 1 && lot.idx % 2 === 0, ww = o.wingW; if (w - ww < 5.5) return;
    if (R('odd') < o.odd) return; // a lot that never got its wing
    const back = avail > o.yard + 9 && rnd(o.seed, 'pair', lot.id.split('/')[0], lot.side, lot.idx >> 1) < o.rearShare, L = back ? Math.min(20, avail - o.rearD) : Math.min(avail < o.wingL + 5 ? avail : avail - 6, o.wingL * (.85 + .3 * Rr('wl')));
    c.put(onRight && !single ? c.rect(w - ww, w, y0, y0 + L) : c.rect(0, ww, y0, y0 + L), 'wing', c.st, lot);
    if (back) c.put(c.rect(0, w, y0 + L, y0 + L + o.rearD), 'rear', c.st, lot);
  },
  // C: the law fills the lot: courtyard, wing, rear building, again and again until two thirds are covered
  law(lot, o, c) {
    const { R, w, avail } = c, onRight = lot.idx % 2 === 0, ww = o.wingW; let y = c.y0, left = avail, covered = w * o.front, n = 0; if (R('odd') < o.odd * .6) return;
    while (left > 6 && n++ < 3) {
      let d = o.rearD, Y = o.yard; const both = w >= 21 && w - 2 * ww > 8;
      if (left < Y + 5) { if (w - ww > 5.5) c.put(onRight ? c.rect(w - ww, w, y, y + left) : c.rect(0, ww, y, y + left), 'wing', c.st, lot); return; }
      if (left < Y + d) d = left - Y; else if (left - Y - d < Y + 5) Y = Math.min(left - d, Y * 1.6); // last rear building moves to the back boundary
      const add = (both ? 2 : 1) * ww * Y + w * d; if (covered + add > c.area * o.cover + 25) { c.put(onRight ? c.rect(w - ww, w, y, y + Y) : c.rect(0, ww, y, y + Y), 'wing', c.st, lot); return; }
      if (w - ww > 5.5) { c.put(onRight ? c.rect(w - ww, w, y, y + Y) : c.rect(0, ww, y, y + Y), 'wing', c.st, lot); if (both) c.put(onRight ? c.rect(0, ww, y, y + Y) : c.rect(w - ww, w, y, y + Y), 'wing', c.st, lot); }
      c.put(c.rect(0, w, y + Y, y + Y + d), 'rear', c.st, lot); covered += add; y += Y + d; left -= Y + d;
    }
  },
  // D: only a small stair at the back; the rear buildings form one row for the whole Block, see middleRow
  middle(lot, o, c) { const { R, w, y0 } = c; if (R('stair') < .55) { const x = w * (.35 + .3 * R('sx')); c.put(c.rect(x - 2.2, x + 2.2, y0, y0 + 2 + 1.5 * R('sd')), 'wing', c.st, lot); } },
  // Rows: every wing on the same side, a comb
  comb(lot, o, c) { const { R, Rr, w, y0, avail } = c; if (R('odd') < o.odd) return; const ww = Math.min(o.wingW, w * .55), L = Math.min(avail - 3, o.wingL * (.7 + .5 * Rr('wl')) * (.9 + .2 * R('wl'))); if (L > 2) c.put(c.rect(0, ww, y0, y0 + L), 'wing', c.st - 1, lot); if (avail > L + 16 && R('sh') < .12) c.put(c.rect(0, 3.5, y0 + avail - 4, y0 + avail), 'shed', 1, lot); },
  back2back(lot, o, c) { const { R, Rr, w, y0, avail } = c; if (o.group && (lot.idx % o.group === 0 || lot.idx % o.group === o.group - 1)) { const l = o.wingL * .7, a = lot.idx % o.group === 0; return c.put(a ? c.rect(w - o.wingW, w, y0, y0 + l) : c.rect(0, o.wingW, y0, y0 + l), 'wing', c.st - 1, lot); } if (R('odd') < o.odd) return; const ww = Math.min(o.wingW, w * .55), L = Math.min(avail - 3, o.wingL * (o.wingVary ? 1 - o.wingVary + 2 * o.wingVary * rnd(o.seed, 'pairwl', lot.id.split('/')[0], lot.side, lot.idx >> 1) : .75 + .5 * Rr('wl'))), r = lot.idx % 2 === 0 && lot.idx < lot.n - 1; if (L > 2) c.put(r ? c.rect(w - ww, w, y0, y0 + L) : c.rect(0, ww, y0, y0 + L), 'wing', c.st - 1, lot); },
  none() {},
};
function middleRow(block, o, put) {
  const P = block.p, R = (...k) => rnd(o.seed, 'mid', block.id, ...k), inner = insetBy(P, o.front + o.yard * .9, 0); if (inner.length < 3 || area(inner) < 150) return;
  let e = 0; P.forEach((a, i) => { if (len(sub(P[(i + 1) % P.length], a)) > len(sub(P[(e + 1) % P.length], P[e]))) e = i; });
  const u = unit(sub(P[(e + 1) % P.length], P[e])), n = left(u), v = range(inner, n), h = range(inner, u), H = v[1] - v[0], d = o.rearD, rows = H > 2 * d + o.yard ? 2 : 1; if (H < 8) return;
  for (let r = 0; r < rows; r++) { const D = Math.min(d, H), y = rows === 1 ? (v[0] + v[1] - D) / 2 : r ? v[1] - D : v[0]; let x = h[0] + R('x', r) * 8, k = 0;
    while (x < h[1] - 6 && k < 40) { const run = 1 + Math.floor(R('n', r, k) * 3), on = R('on', r, k) < o.rearShare; const dy = (R('dy', r, k) - .5) * Math.min(6, H - D);
      for (let q = 0; q < run; q++) { const w = 10 + R('w', r, k, q) * 10; if (on && x + w < h[1] + 4) put(and([[[0, 0], [w, 0], [w, D], [0, D]].map(([a, b]) => [u[0] * (x + a) + n[0] * (y + dy + b), u[1] * (x + a) + n[1] * (y + dy + b)])], [inner]).filter(p => area(p) > 45), 'rear', o.storeys - 1); x += w; }
      x += 5 + R('gap', r, k) * 9; k++; } }
}
function villa(lot, o, out, c) {
  const { R, w, depth } = c, g = o.garden + (lot.corner ? 0 : R('g') * .8), k = lot.corner; // on a corner the second street is at x = w
  const dw = Math.min(k ? w - g - 3 : w - 8, 12 + R('bw') * 5), dd = Math.min(11 + R('bd') * 5, k ? lot.tw - g - 3 : depth(w * .3, w * .7) - g - 3); if (dw < 7 || dd < 9) return;
  if (k) { const x = w - g - dw, body = c.rect(x, x + dw, g, g + dd), in2 = insetBy(lot.blockP, g - .1, 0), fit = in2.length > 2 ? and(body, [in2]) : []; fit.forEach(p => { if (area(p) > 85) out.buildings.push({ r: [p], k: 'front', l: 2, lot: lot.id }); }); return; }
  const twin = !lot.corner && R('twinp') >= 0 && lot.n > 1 && rnd(o.seed, 'twin', lot.side, lot.id.split('/')[0], Math.floor(lot.idx / 2)) < o.twins && !(lot.idx === lot.n - 1 && lot.idx % 2 === 0), x = twin ? (lot.idx % 2 ? 0 : w - Math.min(dw, w - 5)) : (w - dw) / 2 + (R('x') - .5) * Math.max(0, w - dw - 8), W2 = twin ? Math.min(dw, w - 5) : dw;
  const parts = [...c.rect(x, x + W2, g, g + dd)]; if (R('bay') < .6) parts.push(...c.rect(x + W2 * .1, x + W2 * .5, g + dd - .5, g + dd + 3)); if (R('bay2') < .35) parts.push(...c.rect(x + W2 * .55, x + W2 * .9, g - 1.6, g + 1));
  const u = or(parts); u.forEach(p => { if (area(p) > 40) out.buildings.push({ r: [p], k: 'front', l: 2, lot: lot.id }); });
}

// ---------- everything ----------
const BASE = { seed: 1, size: 560, streets: 'grid', blockL: 140, blockD: 84, street: 15, wide: 20, main: 24, vary: 1, squares: 1, lotW: 18, lotD: 60, cornerW: 1.15, lotVary: .14, run: 4, front: 12.5, garden: 0, gaps: 0, odd: .08, rear: 'pairs', kind: 'closed', wingW: 5.5, wingL: 12, yard: 11, rearD: 10.5, rearShare: .5, group: 0, gapW: 6, cover: .667, cut: 3, storeys: 4, twins: .3 };
function generate(opt) {
  const o = { ...BASE, ...opt }, out = { ground: 'street', streets: [], blocks: [], lots: [], buildings: [], trees: [], greens: [] };
  streets(o, out);
  const usable = out.blocks.filter(b => b.p.length > 2).sort((a, b) => Math.abs(area(a.p) - 6500) - Math.abs(area(b.p) - 6500) + (len(centre(a.p)) - len(centre(b.p))) * 12);
  const nS = o.squares ? Math.max(1, Math.round(out.blocks.length / 22)) : 0, sq = []; for (const b of usable) { if (sq.length >= nS) break; if (area(b.p) > 3000 && sq.every(s => len(sub(centre(s.p), centre(b.p))) > 220)) { b.kind = 'square'; sq.push(b); } }
  let net = 0;
  for (const b of out.blocks) { if (b.p.length < 3) continue; if (b.kind === 'square') { square(b, o, out, sq.indexOf(b)); continue; } net += area(b.p);
    const oo = o.mix && o.mix(b, o, out) || o, lots = lotsOf(b, oo); out.lots.push(...lots); if (oo.garden || oo.green) out.greens.push([insetBy(b.p, 0, o.cut)]); place(b, lots, oo, out); }
  for (const s of out.streets) if (s.w >= 20) treesAlong(s, out, o); // trees only from 20 m
  const built = out.buildings.filter(b => b.k !== 'public').reduce((t, b) => t + areaOf(b.r), 0), all = Math.abs(area(out.outline)), land = out.blocks.filter(b => b.kind !== 'square' && b.p.length > 2);
  out.streets = []; // drawn as ground
  for (const b of out.blocks) if (b.p.length > 2) b.draw = insetBy(b.p, 0, o.cut); out.stats = { main: out.buildings.filter(b => b.k === 'front' || b.k === 'public').length, blocks: land.length, perBlock: out.buildings.filter(b => b.k === 'front').length / land.length, cover: built / net, street: 1 - net / all, behind: out.buildings.filter(b => b.k === 'wing' || b.k === 'rear').reduce((t, b) => t + areaOf(b.r), 0) / built };
  return out;
}
function square(b, o, out, i) {
  const c = centre(b.p); let e = 0; b.p.forEach((a, k) => { const n = b.p.length; if (len(sub(b.p[(k + 1) % n], a)) > len(sub(b.p[(e + 1) % n], b.p[e]))) e = k; }); const u = unit(sub(b.p[(e + 1) % b.p.length], b.p[e])), n = left(u);
  if (i === 0) { const r = (x0, x1, y0, y1) => [[x0, y0], [x1, y0], [x1, y1], [x0, y1]].map(([x, y]) => [c[0] + u[0] * x + n[0] * y, c[1] + u[1] * x + n[1] * y]); out.buildings.push({ r: [or([r(-24, 18, -9, 9), r(2, 11, -14, 14), r(-31, -23, -5, 5), r(17, 24, -5, 5)])[0]], k: 'public', l: 0 }); }
  const q = insetBy(b.p, 5, 0); q.forEach((a, k) => { const z = q[(k + 1) % q.length], L = len(sub(z, a)), m = Math.floor(L / 9); for (let t = 0; t < m; t++) out.trees.push([a[0] + (z[0] - a[0]) * t / m, a[1] + (z[1] - a[1]) * t / m]); });
}
function treesAlong(s, out) { const [a, b] = s.p, L = len(sub(b, a)); if (L < 20) return; const u = unit(sub(b, a)), n = left(u);
  for (let t = 14; t < L - 10; t += 9) for (const k of [1, -1]) { const q = [a[0] + u[0] * t + n[0] * k * (s.w / 2 - 3.2), a[1] + u[1] * t + n[1] * k * (s.w / 2 - 3.2)]; if (out.streets.every(z => z === s || segDist(q, z.p[0], z.p[1]) > z.w / 2 + 2) && inside(out.outline, q) && !(out.star && len(sub(q, out.star)) < 50)) out.trees.push(q); } }
root.CityGru = { generate, BASE, area, rnd, gridCell, lotsOf, place, insetBy, half, clean, range, centre, treesAlong, inside };
if (typeof module !== 'undefined') module.exports = root.CityGru;
})(typeof window !== 'undefined' ? window : globalThis);
