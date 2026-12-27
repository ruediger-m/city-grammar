// PROTOTYPE, throwaway. Copied from prototype/contemporary-plan. New: it takes its outline from Growth (o.Q), continues older streets (o.snap) and knows Block sides without a street (b.blind).
// Contemporary plan: Streets -> Blocks -> Lots -> Placement, all in metres.
(function (root) {
const C = root.ClipperLib || require('./clipper.js'), K = 1000;
// ---------- helpers ----------
function rnd(seed, ...key) { let h = 2166136261 ^ seed; for (const ch of key.join('|')) { h ^= ch.charCodeAt(0); h = Math.imul(h, 16777619); } h ^= h >>> 15; h = Math.imul(h, 2246822507); h ^= h >>> 13; h = Math.imul(h, 3266489909); h ^= h >>> 16; return (h >>> 0) / 4294967296; }
const add = (a, b, t = 1) => [a[0] + b[0] * t, a[1] + b[1] * t], sub = (a, b) => [a[0] - b[0], a[1] - b[1]], dot = (a, b) => a[0] * b[0] + a[1] * b[1], len = a => Math.hypot(a[0], a[1]);
const unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; }, left = a => [-a[1], a[0]], neg = a => [-a[0], -a[1]], lerp = (a, b, t) => a + (b - a) * t;
const area = p => { let a = 0; p.forEach((q, i) => { const r = p[(i + 1) % p.length]; a += q[0] * r[1] - r[0] * q[1]; }); return a / 2; };
const centre = p => { let x = 0, y = 0, a = 0; p.forEach((q, i) => { const r = p[(i + 1) % p.length], k = q[0] * r[1] - r[0] * q[1]; a += k; x += (q[0] + r[0]) * k; y += (q[1] + r[1]) * k; }); return [x / (3 * a), y / (3 * a)]; };
// keep the side of the line through o where (p-o).n >= 0
function half(p, o, n) { const r = []; for (let i = 0; i < p.length; i++) { const a = p[i], b = p[(i + 1) % p.length], da = dot(sub(a, o), n), db = dot(sub(b, o), n); if (da >= 0) r.push(a); if (da * db < 0) { const t = da / (da - db); r.push([a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t]); } } return r; }
const range = (p, n) => { const v = p.map(q => dot(q, n)); return [Math.min(...v), Math.max(...v)]; };
const sides = p => p.map((a, i) => { const b = p[(i + 1) % p.length], u = unit(sub(b, a)); return { a, b, u, n: left(u), L: len(sub(b, a)) }; });
function clean(p, d = .5) { const r = []; for (const q of p) if (!r.length || len(sub(q, r[r.length - 1])) > d) r.push(q); while (r.length > 2 && len(sub(r[0], r[r.length - 1])) <= d) r.pop(); return r; }
// d: one distance, or one per side. Only for convex shapes
const inset = (p, d) => { let r = p; sides(p).forEach((s, i) => { const k = Array.isArray(d) ? d[i] : d; r = half(r, add(s.a, s.n, k), s.n); }); return clean(r, .05); };
const inside = (p, q) => sides(p).every(s => dot(sub(q, s.a), s.n) >= -1e-6); // convex, anticlockwise
const segDist = (q, a, b) => { const d = sub(b, a), t = Math.max(0, Math.min(1, dot(sub(q, a), d) / (dot(d, d) || 1))); return len(sub(q, add(a, d, t))); };
const ptDist = (q, p) => inside(p, q) ? 0 : Math.min(...p.map((a, i) => segDist(q, a, p[(i + 1) % p.length])));
const cross = (P, Q) => sides(P).some(s => Q.every(q => dot(sub(q, s.a), s.n) <= 1e-6)) || sides(Q).some(s => P.every(q => dot(sub(q, s.a), s.n) <= 1e-6)) ? false : true;
const polyDist = (P, Q) => cross(P, Q) ? 0 : Math.min(...P.map(q => ptDist(q, Q)), ...Q.map(q => ptDist(q, P)));
const shrink = P => { const c = centre(P); return P.map(q => add(c, sub(q, c), .985)); }, overlap = (P, Q) => cross(shrink(P), shrink(Q));
function hull(ps) { ps = ps.slice().sort((a, b) => a[0] - b[0] || a[1] - b[1]); const h = z => { const r = []; for (const p of z) { while (r.length > 1 && (r[r.length - 1][0] - r[r.length - 2][0]) * (p[1] - r[r.length - 2][1]) - (r[r.length - 1][1] - r[r.length - 2][1]) * (p[0] - r[r.length - 2][0]) <= 1e-6) r.pop(); r.push(p); } r.pop(); return r; }; return [...h(ps), ...h(ps.slice().reverse())]; }
const box = (o, u, x0, x1, y0, y1) => { const n = left(u); return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]].map(([x, y]) => [o[0] + u[0] * x + n[0] * y, o[1] + u[1] * x + n[1] * y]); };
const longest = p => sides(p).reduce((a, b) => b.L > a.L ? b : a);
const LV = h => h * 3.1 + .6; // wall height from storeys

// ---------- Streets: cut the site in two, again and again ----------
function cutSite(poly, o, out, key, level, main) {
  const R = (...k) => rnd(o.seed, 'cut', key, ...k), u0 = main, v0 = left(u0), ru = range(poly, u0), rv = range(poly, v0), l = ru[1] - ru[0], d = rv[1] - rv[0];
  const kl = Math.max(1, Math.round((l + o.street) / (o.blockL + o.street))), kd = Math.max(1, Math.round((d + o.street) / (o.blockD + o.street)));
  if (kl < 2 && kd < 2) { out.blocks.push({ p: poly, id: key, path: [] }); return; }
  const axis = o.axis && level === 0, acrossL = axis || (kl > 1 && (kd < 2 || l / o.blockL >= d / o.blockD)), k = acrossL ? kl : kd, r = acrossL ? ru : rv, n0 = acrossL ? u0 : v0;
  const j = axis ? Math.max(1, Math.round(k * .5)) : k % 2 ? (R('odd') < .5 ? (k - 1) / 2 : (k + 1) / 2) : k / 2, step = (r[1] - r[0]) / k;
  const tee = o.tee && level > 1 && k === 2, sgn = key.endsWith('a') ? 1 : -1;
  const at = r[0] + step * j + (tee ? sgn * (.16 + .12 * R('at')) * step : (R('at') - .5) * step * (o.tee ? .2 : .46) * o.vary), tilt = axis && o.slant ? (R('side') < .5 ? -1 : 1) * o.slant * (.8 + .4 * R('tilt')) : (R('tilt') - .5) * .16 * o.vary, n = unit(add(n0, left(n0), tilt));
  const last = k === 2 && (acrossL ? kd < 2 : kl < 2), path = o.paths && last && level > 1, w = axis ? o.axisW : path ? o.pathW : level < 2 ? o.wide : o.street;
  let o0 = add(centre(poly), n0, at - dot(centre(poly), n0)); { let bd = step * .34; for (const z of o.snap || []) if (Math.abs(dot(z.d, n0)) < .4) { const d = Math.abs(dot(z.q, n0) - at); if (d < bd) { bd = d; o0 = z.q; } } } let A = half(poly, add(o0, n, -w / 2), neg(n)), B = half(poly, add(o0, n, w / 2), n); if (A.length < 3 || B.length < 3 || area(A) < 1500 || area(B) < 1500) { o0 = add(centre(poly), n0, at - dot(centre(poly), n0)); A = half(poly, add(o0, n, -w / 2), neg(n)); B = half(poly, add(o0, n, w / 2), n); }
  if (A.length < 3 || B.length < 3 || area(A) < 1500 || area(B) < 1500) { out.blocks.push({ p: poly, id: key, path: [] }); return; }
  const dir = left(n), strip = half(half(poly, add(o0, n, -w / 2), n), add(o0, n, w / 2), neg(n)), e = range(strip, dir), z = t => add(o0, dir, t - dot(o0, dir));
  const s = { p: [z(e[0]), z(e[1])], w, strip, axis, path }; out.streets.push(s); if (axis || path) out.greenWays.push(s);
  cutSite(clean(A), o, out, key + 'a', level + 1, main); cutSite(clean(B), o, out, key + 'b', level + 1, main);
}
function apartmentStreets(o, out) {
  const R = (...k) => rnd(o.seed, 'out', ...k), h = o.size / 2, j = k => (R(k) - .5) * h * .2 * o.vary, f = o.flat || .8;
  const Q = [[-h + j(1), -h * f + j(2)], [h + j(3), -h * f + j(4)], [h + j(5), h * f + j(6)], [-h + j(7), h * f + j(8)]]; out.outline = Q;
  // south side: park. north side: the busy road
  const [a, b] = Q, S = sides(Q)[0]; out.under.push({ r: [[add(add(a, S.u, -600), S.n, -90), add(add(b, S.u, 600), S.n, -90), add(b, S.u, 600), add(a, S.u, -600)]], k: 'green' });
  const N = sides(Q)[2]; out.north = N; out.south = S;
  out.under.push({ r: [box(N.a, N.u, -600, N.L + 600, -o.main, .5)], k: 'street' }); [1, 3].forEach(i => { const s = sides(Q)[i]; out.under.push({ r: [box(s.a, s.u, i === 1 ? 0 : -o.main, s.L + (i === 1 ? o.main : 0), -o.street, .5)], k: 'street' }); });
  out.under.push({ r: [box(S.a, S.u, -o.street, S.L + o.street, -7, .5)], k: 'street' }); out.under.push({ r: [Q], k: 'street' });
  for (const y of [-14, -30, -52, -70]) for (let t = -200; t < S.L + 200; t += 13) if (R('pt', y, t) < .62) out.trees.push(add(add(S.a, S.u, t + R('pu', y, t) * 8), S.n, y + R('pv', y, t) * 9));
  for (let t = 6; t < N.L; t += 10) out.trees.push(add(add(N.a, N.u, t), N.n, -4));
  cutSite(Q, o, out, 'b', 0, S.u);
}

// ---------- Placement in a Block that stays whole ----------
// A row of buildings behind each street. Every side owns its first corner, so all pieces stay simple quads
function edge(P, o, R, put, e) {
  const S = sides(P), n = S.length, g = e.garden, D = e.depth, I = inset(P, g); if (I.length < 3) return;
  const T = sides(I), done = [];
  { const sk = e.skip; if (P.blind) e = { ...e, skip: (s, i, T) => (sk && sk(s, i, T)) || P.blind(s) }; }
  T.forEach((s, i) => {
    const t = T[(i + 1) % T.length]; if (e.skip && e.skip(s, i, T)) return;
    let q = half(I, add(s.a, s.n, D), neg(s.n)); const skipNext = e.skip && e.skip(t, (i + 1) % T.length, T); if (!skipNext) q = half(q, add(t.a, t.n, D), t.n); if (q.length < 3) return;
    const r = range(q, s.u), x0 = dot(s.a, s.u), L0 = r[0] - x0, L = r[1] - r[0]; if (L < 9) return;
    // sequence of buildings and gaps
    const own = e;
    if (own.short && own.short(s)) e = { ...own, len: [16, 23], gapP: 1, gap: [8, 14], cornerGap: 1 };
    const seq = []; let sum = 0, k = 0; const lastGap = R('cg', i) < e.cornerGap;
    while (sum < L - e.len[0] * .6 && k < 40) { const w = Math.max(k ? 0 : D + 5, lerp(e.len[0], e.len[1], R('w', i, k))); if (k) { const gap = R('g', i, k) < e.gapP ? lerp(e.gap[0], e.gap[1], R('gw', i, k)) : 0; if (gap && sum + gap + e.len[0] < L) { seq.push([gap, 0]); sum += gap; } } seq.push([w, 1]); sum += w; k++; }
    if (lastGap) { const w = lerp(e.gap[0], e.gap[1], R('cw', i)); if (sum > e.len[0] * 1.5) { seq.push([w, 0]); sum += w; } }
    const fixed = seq.reduce((a, b) => a + (b[1] ? 0 : b[0]), 0), f = (L - fixed) / (sum - fixed); let x = r[0];
    seq.forEach(([w, on], m) => { if (!on) { x += w; return; } const w1 = w * f; let b = half(half(q, add([0, 0], s.u, x), s.u), add([0, 0], s.u, x + w1), neg(s.u)); const first = m === 0;
      const jog = first || m === seq.length - 1 || x - r[0] < D + 1 ? 0 : Math.floor(R('j', i, m) * 3) * e.jog; if (jog) b = b.map(c => add(c, s.n, jog)); x += w1; if (b.length > 2 && area(b) > 70) { const rr = range(b, s.u); if (rr[1] - rr[0] > 7) put(b, e.storeys(R('st', i, m), s)); } }); e = own;
  });
}
// part of the range along u in which the Block has nearly its full length across
function useful(I, u) { const v = left(u), r = range(I, u), w = x => { const c = half(half(I, add([0, 0], u, x - .05), u), add([0, 0], u, x + .05), neg(u)); if (!c.length) return 0; const q = range(c, v); return q[1] - q[0]; }; let m = 0; for (let x = r[0]; x < r[1]; x++) m = Math.max(m, w(x)); let a = r[0] + .1, b = r[1] - .1; while (w(a) < m * .8 && a < b) a += .5; while (w(b) < m * .8 && b > a) b -= .5; return [a, b]; }
// parallel rows across the Block, ends to the street
function bars(P, o, R, put, e, along) {
  const I = inset(P, e.garden); if (I.length < 3) return; const u = along, v = left(u), r = useful(I, u), W = r[1] - r[0], n = Math.max(1, Math.floor((W + e.space) / (e.depth + e.space))), sp = n > 1 ? (W - n * e.depth) / (n - 1) : 0;
  for (let i = 0; i < n; i++) { const x = n > 1 ? r[0] + i * (e.depth + sp) : (r[0] + r[1] - e.depth) / 2, st = half(half(I, add([0, 0], u, x), u), add([0, 0], u, x + e.depth), neg(u)); if (st.length < 3) continue;
    // chord that both long walls can use
    const lo = Math.max(...[.05, e.depth - .05].map(d => { const c = half(half(I, add([0, 0], u, x + d - .04), u), add([0, 0], u, x + d + .04), neg(u)); return c.length ? range(c, v)[0] : 1e9; })), hi = Math.min(...[.05, e.depth - .05].map(d => { const c = half(half(I, add([0, 0], u, x + d - .04), u), add([0, 0], u, x + d + .04), neg(u)); return c.length ? range(c, v)[1] : -1e9; }));
    let L = hi - lo; if (L < 14) continue; const cut = Math.min(L * .2, R('cut', i) * 9), top = R('end', i) < .5; let a = top ? lo : lo + cut, b = top ? hi - cut : hi; const parts = b - a > 62 ? [[a, (a + b) / 2 - 5], [(a + b) / 2 + 5, b]] : [[a, b]], st0 = e.storeys(R('st', i), { n: v });
    parts.forEach(([p, q]) => { const m = Math.max(1, Math.round((q - p) / 21)); for (let k = 0; k < m; k++) put(box([0, 0], u, x, x + e.depth, p + (q - p) * k / m, p + (q - p) * (k + 1) / m), st0); });
  }
}
// freestanding buildings in staggered rows
function points(P, o, R, put, e) {
  const I = inset(P, e.garden), s = longest(P), u = s.u, v = s.n; if (I.length < 3) return; const r = useful(I, v), H = r[1] - r[0], d = e.depth, n = Math.max(1, Math.floor((H + e.space) / (d + e.space))), sp = n > 1 ? (H - n * d) / (n - 1) : 0;
  for (let i = 0; i < n; i++) { const y = n > 1 ? r[0] + i * (d + sp) : (r[0] + r[1] - d) / 2; let lo = -1e9, hi = 1e9; for (const t of [.05, d - .05]) { const c = half(half(I, add([0, 0], v, y + t - .04), v), add([0, 0], v, y + t + .04), neg(v)); if (!c.length) { lo = 1; hi = 0; break; } const q = range(c, u); lo = Math.max(lo, q[0]); hi = Math.min(hi, q[1]); }
    const W = lerp(e.len[0], e.len[1], .5), odd = i % 2, full = Math.floor((hi - lo + e.space) / (W + e.space)), m = odd && full > 1 ? full - 1 : full; if (m < 1) continue; const free = hi - lo - m * W, gap = odd && full > 1 ? free / (m + 1) : m > 1 ? free / (m - 1) : 0;
    for (let k = 0; k < m; k++) { const w = Math.min(lerp(e.len[0], e.len[1], R('w', i, k)), W + Math.max(0, gap - e.space * .8)), c = lo + (odd && full > 1 ? gap : m > 1 ? 0 : free / 2) + k * (W + gap) + W / 2, dd = d * (.92 + .16 * R('d', i, k)), slack = 2 * R('sy', i, k) - 1; let x0 = c - w / 2, x1 = c + w / 2; if (x0 < lo) { x1 += lo - x0; x0 = lo; } if (x1 > hi) { x0 -= x1 - hi; x1 = hi; }
      const yy = y + (d - Math.min(d, dd)) / 2 + (n > 2 && i > 0 && i < n - 1 ? slack * 1.5 : 0); put(box([0, 0], u, x0, x1, yy, yy + Math.min(d, dd)), e.storeys(R('st', i, k), s)); } }
}
// one or two freestanding buildings in the middle of a Block with a built edge
function middle(P, o, R, put, e, mine) {
  const I = inset(P, e.garden + e.depth + 15); if (I.length < 3 || area(I) < 120) return; const s = longest(P); let placed = 0;
  for (let t = 0; t < 30 && placed < e.inner; t++) { const w = 15 + R('iw', t) * 5, d = 14 + R('id', t) * 3, r = range(I, s.u), q = range(I, s.n); if (r[1] - r[0] < w || q[1] - q[0] < d) continue; const b = box([0, 0], s.u, ...(x => [x, x + w])(lerp(r[0], r[1] - w, R('ix', t))), ...(y => [y, y + d])(lerp(q[0], q[1] - d, R('iy', t)))); if (b.every(c => inside(I, c)) && mine.every(m => polyDist(m, b) > 14.5)) { put(b, 3); placed++; } }
}
const pick = (x, list) => { for (const [p, v] of list) { if (x < p) return v; x -= p; } return list[list.length - 1][1]; };
function fillBlock(b, o, out) {
  const R = (...k) => rnd(o.seed, 'pl', b.id, ...k), mine = [], P = b.p, c = centre(P), blind0 = b.blind && (P.blind = s => b.blind.some(z => Math.abs(dot(sub(z[0], s.a), s.n)) < o.garden + 1 && Math.abs(dot(unit(sub(z[1], z[0])), s.u)) > .99)), N = out.north, S = out.south, tN = Math.max(0, dot(sub(c, N.a), N.n)), tS = Math.max(0, dot(sub(c, S.a), S.n)), t = tN / (tN + tS); b.t = t;
  const put = (p, st) => { mine.push(p); out.buildings.push({ r: [p], k: 'front', l: st, block: b.id }); };
  let type = o.place; if (type === 'bands') type = t < .3 ? 'edge' : t < .68 ? 'bars' : 'loose'; if (type === 'mix') type = pick(R('type'), o.mix);
  if (type === 'calm') type = t > .72 ? 'loose' : pick(R('type'), o.mix); b.type = type;
  const st = (lo, hi) => (x, s) => { const v = lo + Math.floor(x * (hi - lo + 1)); return Math.max(2, v + (o.lower && t > .7 ? -1 : 0)); }, base = { garden: o.garden, depth: o.depth, len: [15, 26], jog: o.jog, storeys: st(o.st[0], o.st[1]), short: o.parkShort ? s => dot(s.n, S.n) > .9 && tS < 16 + o.blockD * .9 : null };
  const busy = s => dot(s.n, N.n) > .8 && t < .3, park = s => dot(s.n, S.n) > .8 && t > .66;
  if (type === 'edge') { edge(P, o, R, put, { ...base, gapP: o.gapP, gap: [o.gap * .75, o.gap * 1.5], cornerGap: o.cornerGap }); if (o.inner) middle(P, o, R, put, { ...base, inner: o.inner }, mine); }
  if (type === 'loose') { edge(P, o, R, put, { ...base, garden: o.garden + 1, depth: 15, len: [15, 22], gapP: 1, gap: [o.gap * .9, o.gap * 1.4], cornerGap: 1, jog: o.jog }); if (o.inner) middle(P, o, R, put, { ...base, inner: o.inner }, mine); }
  if (type === 'bars') { const s = longest(P), u = Math.abs(dot(s.u, N.u)) > .7 ? s.u : left(s.u); bars(P, o, R, put, { ...base, depth: 13, space: o.space, garden: o.garden + 1 }, u); }
  if (type === 'points') points(P, o, R, put, { ...base, depth: 16, len: [16, 22], space: o.space * .55, garden: o.garden + 1 });
  if (type === 'closed') { let k = 0; edge(P, o, R, put, { ...base, gapP: o.gapP * .5, gap: [6, o.gap * 1.2], cornerGap: o.cornerGap * .4 }); }
  if (type === 'U') { const T = sides(P), cand = T.map((s, i) => [s, i]).filter(([s]) => s.L > 30 && !(base.short && base.short(s))).sort((a, z) => (R('open', a[1]) - (park(a[0]) ? 9 : 0) + (busy(a[0]) ? 9 : 0)) - (R('open', z[1]) - (park(z[0]) ? 9 : 0) + (busy(z[0]) ? 9 : 0)))[0][0]; edge(P, o, R, put, { ...base, gapP: o.gapP * .35, gap: [6, 14], cornerGap: .12, skip: s => dot(s.n, cand.n) > .97 }); }
  if (type === 'angles') { const two = R('rot') < .5 ? 0 : 1; edge(P, o, (k, i, ...z) => k === 'cg' ? (i % 2 === two ? 0 : 1) : R(k, i, ...z), put, { ...base, gapP: 0, gap: [12, 20], cornerGap: .5 }); }
  // small Blocks: drop a building that comes too close to one it doesn't touch
  for (let i = mine.length - 1; i > 0; i--) if (mine.some((m, j) => { if (j >= i) return false; const d = polyDist(m, mine[i]); if (!d && overlap(m, mine[i])) return true; return d > .1 && d < 6 && !mine.some((z, k) => k !== i && k !== j && polyDist(z, m) < .1 && polyDist(z, mine[i]) < .1); })) { const p = mine.splice(i, 1)[0]; out.buildings = out.buildings.filter(b => b.r[0] !== p); }
  court(P, mine, R, out, o);
}
function court(P, mine, R, out, o) { // lawn, trees, a playground, paths from the gaps
  out.greens.push([P]); const I = inset(P, 2), c = centre(P), far = q => Math.min(99, ...mine.map(m => ptDist(q, m))), s = longest(P), a = range(I, s.u), b = range(I, s.n), n = Math.round(area(P) / 260), T = [];
  let best = null; for (let i = 0; i < 24; i++) { const q = add(add([0, 0], s.u, lerp(a[0], a[1], R('px', i))), s.n, lerp(b[0], b[1], R('py', i))); if (!inside(inset(P, 14), q)) continue; const f = far(q); if (f > 9 && (!best || len(sub(q, c)) < len(sub(best, c)))) best = q; }
  if (best) out.play.push(best);
  for (let i = 0; i < n * 3 && T.length < n; i++) { const q = add(add([0, 0], s.u, lerp(a[0], a[1], R('tx', i))), s.n, lerp(b[0], b[1], R('ty', i))); if (inside(I, q) && far(q) > 4 && (!best || len(sub(q, best)) > 8) && T.every(z => len(sub(z, q)) > 6)) T.push(q); }
  // footpaths: from the playground out through the gaps
  if (best) { const outs = []; sides(P).forEach(z => { for (let t = 6; t < z.L - 5; t += 3) { const q = add(z.a, z.u, t); let f = 99; for (let k = 0; k <= 20; k++) f = Math.min(f, far(lerpP(q, best, k / 20))); if (f > 2.5) outs.push([q, f, len(sub(q, best))]); } }); outs.sort((a, b) => b[1] - a[1] || a[2] - b[2]); const got = []; for (const [q] of outs) if (got.length < 4 && got.every(g => len(sub(g, q)) > 32)) got.push(q); got.forEach(q => out.paths.push([q, best])); for (let i = T.length - 1; i >= 0; i--) if (got.some(q => segDist(T[i], q, best) < 2.6)) T.splice(i, 1); }
  out.trees.push(...T.map(q => [...q, 2.2 + R('r', q[0]) * 1.2]));
}
function special(b, o, out, kind) { // placeholders: a square, and a kindergarten or school in its garden
  const s = longest(b.p), I = inset(b.p, 4), r = range(I, s.u), v = range(I, s.n), R = (...k) => rnd(o.seed, 'sp', b.id, ...k); b.kind = kind;
  if (kind === 'square') { out.squares.push([b.p]); sides(inset(b.p, 5)).forEach(z => { for (let t = 0; t < z.L - 4; t += 9) out.trees.push(add(z.a, z.u, t)); }); return; }
  out.greens.push([b.p]); const m = (r[0] + r[1]) / 2, w = (r[1] - r[0]) * .32; for (const q of [box([0, 0], s.u, m - w, m + w, v[0] + 2, v[0] + 17), box([0, 0], s.u, m - w, m - w + 16, v[0] + 17, Math.min(v[1] - 3, v[0] + 38))]) if (q.every(z => inside(b.p, z))) out.buildings.push({ r: [q], k: 'public', l: 2, block: b.id, join: 1 });
  for (let i = 0; i < 26; i++) { const q = add(add([0, 0], s.u, lerp(r[0], r[1], R('x', i))), s.n, lerp(v[0], v[1], R('y', i))); if (inside(I, q) && out.buildings.every(z => z.block !== b.id || ptDist(q, z.r[0]) > 4)) out.trees.push(q); }
}

// ---------- Village edge ----------
function villageStreets(o, out) {
  const R = (...k) => rnd(o.seed, 'v', ...k), W = o.siteW / 2, H = o.siteH, j = k => (R(k) - .5) * (o.net === 'ends' ? 24 : o.siteW > 220 ? 64 : 30) * o.vary, y0 = -H / 2, s = o.street, D = o.lotD;
  const Q = o.Q ? o.Q.slice() : [[-W, y0], [W, y0 + j(2) * .2], [W + j(3), y0 + H + j(4)], [-W + j(5), y0 + H + j(6)]]; if (o.kink && !o.Q) for (const i of [3, 2, 1]) { const z = sides(Q)[i]; if (z.L > 170) Q.splice(i + 1, 0, add(add(z.a, z.u, z.L * (.38 + .24 * R('kx', i))), z.n, -o.kink * (.7 + .6 * R('ky', i)))); } out.outline = Q; const S = sides(Q), d = S[0].u;
  if (!o.Q) out.under.push({ r: [box([0, 0], [1, 0], -900, 900, -900, 900)], k: 'field' }, { r: [box(S[0].a, d, -900, 900, -900, 0)], k: 'land' }, { r: [box(S[0].a, d, -900, 900, -10, .2)], k: 'street' }, { r: [Q], k: 'street' });
  if (!o.Q) for (let i = -14; i < 26; i++) { if (R('old', i) < .12) continue; const x = i * 21 + R('ox', i) * 5, w = 10 + R('ow', i) * 5, q = 13 + R('oy', i) * 5; out.buildings.push({ r: [box(S[0].a, d, x, x + w, -q - 11 - R('od', i) * 4, -q)], k: 'old', l: 2 }); if (R('os', i) < .6) out.buildings.push({ r: [box(S[0].a, d, x + 1, x + 9, -q - 34, -q - 24)], k: 'old', l: 1 }); }
  const reg = (p, side, extra) => { p = clean(p, .3); if (p.length > 2 && area(p) > 250) out.blocks.push({ p, front: side, id: 'v' + out.blocks.length, ...extra }); };
  if (o.net === 'ends') { // short streets into the field, each with a turning circle
    const n = Math.max(1, Math.round((2 * W) / (2 * D + s))), cw = S[0].L / n, up = left(d);
    for (let i = 0; i < n; i++) { const xa = cw * i, m = xa + cw / 2, P = x => add(S[0].a, d, x); let col = Q; if (i) col = half(col, P(xa), d); if (i < n - 1) col = half(col, P(xa + cw), neg(d)); const top = Math.min(range(half(half(col, P(m - 12), d), P(m + 12), neg(d)), up)[1]) - dot(S[0].a, up), end = top - 24 - 11 - 2 + 0;
      const L = half(half(col, P(m - s / 2), neg(d)), add(P(m), up, end), neg(up)), Rr = half(half(col, P(m + s / 2), d), add(P(m), up, end), neg(up)), T = half(col, add(P(m), up, end), up);
      reg(L, { a: P(m - s / 2), u: up, L: end }); reg(Rr, { a: add(P(m + s / 2), up, end), u: neg(up), L: end }); out.circles.push({ c: add(P(m), up, end), r: 11 }); reg(half(T, P(m), neg(d)), { a: add(P(xa), up, end + 9), u: d, L: cw / 2, one: 1 }, { circle: 1 }); reg(half(T, P(m), d), { a: add(P(m), up, end + 9), u: d, L: cw / 2, one: 1 }, { circle: 1 }); }
    return; }
  const plain = o.net === 'rows' && o.Q, L0 = plain ? longest(Q) : S[0]; if (plain) { const h = range(Q, L0.n); if (h[1] - h[0] < 46) { reg(Q, { a: L0.a, u: L0.u, L: L0.L }); return; } } // plain rows: long Blocks two Lots deep, parallel to the longest side
  { const v = range(Q, S[0].n), h = v[1] - v[0]; if (!plain && o.Q && h < 2 * D + s + 2 * D + s) { // too shallow for a loop: one row along the old street, or two rows back to back up to the street at the edge
    const far = S.reduce((a, b) => dot(b.n, S[0].n) < dot(a.n, S[0].n) ? b : a), n = S[0].n; if (h < 46) { reg(Q, { a: S[0].a, u: S[0].u, L: S[0].L }); return; }
    if (h < 2 * D + 22) { const m = lerpP(centre(Q), centre(Q), 0), k = unit(sub(n, far.n)); reg(half(Q, m, neg(k)), { a: S[0].a, u: S[0].u, L: S[0].L }); reg(half(Q, m, k), { a: far.a, u: far.u, L: far.L }); return; }
    const k = unit(sub(n, far.n)), m = add(S[0].a, n, D + s / 2), A = half(Q, add(m, k, -s / 2), neg(k)), B = half(Q, add(m, k, s / 2), k), T = clean(B, .5); reg(A, { a: S[0].a, u: S[0].u, L: S[0].L }); if (T.length > 2) { const lo = sides(T).reduce((a, b) => dot(b.n, k) > dot(a.n, k) ? b : a), c = centre(T), r = range(T, k); if (r[1] - r[0] < 46) reg(T, { a: lo.a, u: lo.u, L: lo.L }); else { reg(half(T, c, neg(k)), { a: lo.a, u: lo.u, L: lo.L }); reg(half(T, c, k), { a: far.a, u: far.u, L: far.L }); } } return; } }
  // a loop: out from the village street, along the field side, and back. Houses on both sides
  let I = plain ? Q : inset(Q, S.map((_, i) => i ? D + s / 2 : 0)); const cut = o.bend; // cut the two far corners
  if (!plain) for (const [x, y] of S.slice(1, -1).map((x, i) => [x, S[i + 2]]).filter(([x, y]) => dot(x.u, y.u) < .6)) { const n = unit(add(x.n, y.n)), k = Math.min(...I.map(p => dot(p, n))); I = half(I, add([0, 0], n, k + cut), n); } if (!plain) I = clean(I, 2);
  const T = sides(I), field = T.map((t, i) => ({ t, i })).filter(({ t }) => dot(t.n, S[0].n) < .9);
  if (!plain) field.forEach(({ t, i }) => { const p = T[(i + T.length - 1) % T.length], q = T[(i + 1) % T.length]; let r = half(Q, add(t.a, t.n, -s / 2), neg(t.n)); if (field.some(f => f.t === p)) r = half(r, t.a, unit(sub(t.u, neg(p.u)))); if (field.some(f => f.t === q)) r = half(r, t.b, unit(sub(neg(t.u), q.u))); reg(r, { a: add(t.b, t.n, -s / 2), u: neg(t.u), L: t.L }, { rim: 1 }); });
  if (I.length < 3) return;
  // the inside: rows of two Lots back to back, with a street between the rows
  const In = plain ? Q : inset(I, T.map(t => dot(t.n, S[0].n) < .9 ? s / 2 : 0)), up = L0.n, v = In.length ? range(In, up) : [0, 0], n = Math.max(1, Math.round((v[1] - v[0] + s) / (2 * D + s) - .2)); if (In.length < 3 || area(In) < 500) return;
  const d1 = plain ? L0.u : d; let rest = In; const rows = [], top = sides(In).reduce((a, b) => dot(b.n, up) < dot(a.n, up) ? b : a), nn = up;
  for (let i = 1; i < n; i++) { const f = i / n, tilt = unit([lerp(up[0], -top.n[0], f), lerp(up[1], -top.n[1], f)]), at = v[0] + (v[1] - v[0] + s) * f - s / 2, c = centre(In), o0 = add(c, up, at - dot(c, up)); rows.push(half(rest, add(o0, tilt, -s / 2), neg(tilt))); rest = half(rest, add(o0, tilt, s / 2), tilt); } rows.push(rest);
  rows.forEach((row, i) => { row = clean(row, 2); const x = range(row, d1), k = Math.max(1, Math.round((x[1] - x[0]) / o.blockL)); let parts = [row]; if (k > 1) { parts = []; let r0 = row; for (let q = 1; q < k; q++) { const at = add([0, 0], d1, x[0] + (x[1] - x[0]) * (q + (R('x', i, q) - .5) * .3 * o.vary) / k); parts.push(half(r0, add(at, d1, -s / 2), neg(d1))); r0 = half(r0, add(at, d1, s / 2), d1); } parts.push(r0); }
    parts.forEach(b => { b = clean(b, 2); if (b.length < 3 || area(b) < 250) return; const Z = sides(b), lo = Z.reduce((a, z) => dot(z.n, up) > dot(a.n, up) ? z : a), hi = Z.reduce((a, z) => dot(z.n, up) < dot(a.n, up) ? z : a), m = unit(sub(lo.n, hi.n)), c = add([0, 0], [0, 0]), depth = -dot(sub(lo.a, hi.a), up);
      const off = add(lerpP(lo.a, lo.b, .5), sub(lerpP(hi.a, hi.b, .5), lerpP(lo.a, lo.b, .5)), .5); reg(half(b, off, neg(m)), { a: lo.a, u: lo.u, L: lo.L }); reg(half(b, off, m), { a: hi.a, u: hi.u, L: hi.L }); }); });
}
const lerpP = (a, b, t) => [lerp(a[0], b[0], t), lerp(a[1], b[1], t)];
function villageLots(b, o, out) { // strips at right angles to the street: single houses, pairs, small apartment buildings
  const f = b.front, R = (...k) => rnd(o.seed, 'vl', b.id, ...k), u = f.u, r = range(b.p, u), x0 = f.one ? r[0] : Math.max(r[0], dot(f.a, u)), x1 = f.one ? r[1] : Math.min(r[1], dot(f.a, u) + f.L), L = x1 - x0; if (L < 9) return;
  let seq = []; if (f.one) seq = [['single', L]]; else { let sum = 0, k = 0; while (sum < L - 7) { const t = R('t', k); const kind = b.flats && k === 0 ? 'flats' : t < o.pairs ? 'pair' : t < o.pairs + o.rows ? 'row' : 'single', w = kind === 'pair' ? 2 * o.pairW : kind === 'row' ? o.rowW * 4 + 6 : kind === 'flats' ? 27 : o.lotW * (1 + (R('w', k) - .5) * 2 * o.lotVary); seq.push([kind, w]); sum += w; k++; } while (seq.length > 1 && L / sum < .9) { const i = seq.length - 1, [, w] = seq[i]; if (seq[i][0] !== 'single') { seq[i] = ['single', o.lotW]; sum += o.lotW - w; if (L / sum >= .9) break; } seq.pop(); sum -= o.lotW; } let q = L / sum; for (;;) { const i = seq.reduce((b, z, k) => z[0] === 'single' && (b < 0 || z[1] < seq[b][1]) ? k : b, -1); if (i < 0 || seq.length < 2 || seq[i][1] * q >= 15.6) break; seq.splice(i, 1); q = L / seq.reduce((t, z) => t + z[1], 0); } seq = seq.map(([a, w]) => [a, w * q]); }
  const deep = z => { const c = half(half(b.p, add([0, 0], u, z - .1), u), add([0, 0], u, z + .1), neg(u)); if (!c.length) return 0; const q = range(c, left(u)); return q[1] - q[0]; };
  { let z = x0; const base = dot(f.a, left(u)); seq = seq.flatMap(([kind, w], i) => { const ends = [z + .3, z + w - .3].map(deep); z += w; return (kind === 'pair' || kind === 'row') && Math.min(...ends) < 21 || kind === 'row' && w < 26 ? (w > 26 ? [['single', w / 2], ['single', w / 2]] : [['single', w]]) : [[kind, w]]; }); }
  let x = x0; const n = seq.length; const lots = [];
  seq.forEach(([kind, w], i) => { const parts = kind === 'pair' ? [w / 2, w / 2] : kind === 'row' ? [(w - 6) / 4 + 3, (w - 6) / 4, (w - 6) / 4, (w - 6) / 4 + 3] : [w]; parts.forEach((pw, k) => { let p = b.p; if (!(i === 0 && k === 0)) p = half(p, add([0, 0], u, x), u); if (!(i === n - 1 && k === parts.length - 1)) p = half(p, add([0, 0], u, x + pw), neg(u)); lots.push({ p: clean(p, .2), kind, k, m: parts.length, w: pw, x, id: `${b.id}/${lots.length}`, block: b, u, a: f.a, group: i }); x += pw; }); });
  out.lots.push(...lots); b.lots = lots;
}
function house(l, o, out) {
  const R = (...k) => rnd(o.seed, 'h', l.id, ...k), G = (...k) => rnd(o.seed, 'hg', l.block.id, l.group, ...k), u = l.u, n = left(u), base = dot(l.a, n), P = l.p, S = sides(P), Y = [];
  const pt = (x, y) => add(add([0, 0], u, x), n, base + y), rect = (x0, x1, y0, y1) => [pt(x0, y0), pt(x1, y0), pt(x1, y1), pt(x0, y1)];
  const ok = (p, d, free) => S.every(s => { const m = Math.min(...p.map(q => dot(sub(q, s.a), s.n))), street = dot(s.u, u) > .995 && Math.abs(dot(s.a, n) - base) < 1, sh = free && Math.abs(Math.abs(dot(s.n, u)) - 1) < .001 && free(dot(s.a, u)); return m >= (street ? 1.4 : sh ? -.01 : d) - .01; });
  const garage = (p, ls) => { if (S.every(s => p.every(q => dot(sub(q, s.a), s.n) > -.02)) && out.circles.every(c => ptDist(c.c, p) > c.r + .5) && ls.every(h => polyDist(h, p) < .06 || polyDist(h, p) > .8)) { out.buildings.push({ r: [p], k: 'shed', l: 1, lot: l.id }); return true; } return false; };
  const south = n[1] > .45, setG = G('set'), y0 = (l.block.circle ? 5 : 0) + (o.sun ? (south ? 13 + setG * 3 : 3 + setG) : 3 + R('set') * 4), x1 = l.x + l.w, roof = (p, along) => out.ridges.push(along ? [mid(p[0], p[3]), mid(p[1], p[2])] : [mid(p[0], p[1]), mid(p[3], p[2])]);
  const push = (p, st, extra) => out.buildings.push({ r: [p], k: 'front', l: st, lot: l.id, ...extra });
  if (l.kind === 'pair') { const first = l.k === 0, shared = first ? x1 : l.x, w = Math.min(l.w - 3, 7.2), d = 11 + G('d') * 1.5, free = x => Math.abs(x - shared) < .05; for (const dd of [d, d - 1.5, d - 3]) for (const y of [y0G(), 3]) { const p = first ? rect(shared - w, shared, y, y + dd) : rect(shared, shared + w, y, y + dd); if (ok(p, 3, free)) { push(p, 2, { pair: l.block.id + '/' + l.group }); roof(p, true); garage(first ? rect(l.x, l.x + 2.95, y + 1.5, y + 7.5) : rect(x1 - 2.95, x1, y + 1.5, y + 7.5), [p]); return; } } l.kind = 'single'; }
  function y0G() { return o.sun ? (south ? 13 + setG * 3 : 3 + setG) : 3.5 + setG * 2.5; }
  if (l.kind === 'row') { const a = l.k === 0 ? 3 : 0, b = l.k === 3 ? 3 : 0, p = rect(l.x + a, x1 - b, y0G() + 1, y0G() + 12.5), free = x => (Math.abs(x - l.x) < .05 && !a) || (Math.abs(x - x1) < .05 && !b); if (ok(p, 3, free)) { push(p, 2, { pair: 'r' + l.block.id + l.group }); roof(p, true); return; } l.kind = 'single'; }
  if (l.kind === 'flats') { for (const [w, d] of [[21, 13], [18, 12.5], [15, 12]]) { const p = rect(l.x + (l.w - w) / 2, l.x + (l.w + w) / 2, 4, 4 + d); if (ok(p, 3)) { push(p, 3); roof(p, true); return; } } }
  // single house: 3 m to every Lot line, garage on the line beside it
  const side = R('side') < .5 ? 1 : 0, wish = (R('tall') < .3 ? 8.5 : 10) + R('w') * 4, dw = (R('tall') < .3 ? 11 : 8.8) + R('d') * 3.4, rg = range(P, u);
  for (const f of [1, .9, .8, .72, .65]) for (const y of [y0, 3, y0 + 4, y0 + 8, y0 + 12]) for (const sd of [side, 1 - side]) { const w = Math.min(wish * f, l.block.circle ? 13 : Math.max(8, l.w - 6)), d = dw * f, lo = Math.max(rg[0], l.x - 12), hi = Math.min(rg[1], x1 + 12), cx = l.block.circle ? (lo + hi) / 2 : (l.x + x1) / 2; for (const x of sd ? [x1 - 3 - w, cx - w / 2, l.x + 3] : [l.x + 3, cx - w / 2, x1 - 3 - w]) { const p = rect(x, x + w, y, y + d); if (area(p) < 62 || !ok(p, 3) || out.circles.some(c => ptDist(c.c, p) < c.r + 3)) continue;
    push(p, 2); const along = w > d * 1.05 || R('ridge') < .35; roof(p, along); if (R('bay') < .5) { const wing = R('wing') < .45, bx = wing ? (R('bx') < .5 ? x : x + w * .48) : x + w * (.15 + .4 * R('bx')), q = rect(bx, bx + w * (wing ? .52 : .4), y + d, y + d + (wing ? 3.4 : 1.8)); if (ok(q, 3)) out.buildings.push({ r: [q], k: 'bay', l: 1, lot: l.id }); }
    const gy = Math.max(5, o.sun && south ? 5 : y + (R('gy') - .3) * 3), gl = 6 + Math.floor(R('gl') * 2) * 2.5, tryG = [[l.x, l.x + 2.95], [x1 - 2.95, x1]]; if (x - l.x < x1 - x - w - .05) tryG.reverse(); if (l.block.circle) tryG.splice(0, 2, [x - 3, x - .02], [x + w + .02, x + w + 3]); for (const [a, b] of tryG) if (garage(rect(a, b, gy, gy + gl), [p])) return; return; } }
}
const mid = (a, b) => lerpP(a, b, .5);
function village(o, out) {
  villageStreets(o, out); const S = sides(out.outline), up = S[0].n, inner = out.blocks.filter(b => !b.circle);
  const near = inner.slice().sort((a, b) => dot(centre(a.p), up) - dot(centre(b.p), up)); for (let i = 0; i < Math.min(o.flats, near.length); i++) near[i].flats = 1;
  for (const b of out.blocks) { out.greens.push([b.p]); villageLots(b, o, out); }
  // placeholders: rain basin in a far corner, a playground in larger areas
  const rim = out.lots.filter(l => l.kind === 'single' && !l.block.circle), c = o.far || out.outline.reduce((a, b) => a[0] + a[1] > b[0] + b[1] ? a : b), bas = rim.slice().sort((a, b) => len(sub(centre(a.p), c)) - len(sub(centre(b.p), c)))[0], skip = new Set(); if (bas && (o.want ? o.want.basin : out.lots.length > 12)) { skip.add(bas.id); out.basin.push(inset(bas.p, 4)); bas.use = 'basin'; }
  if (o.want) for (let k = 0; k < o.want.kinder; k++) { // three Lots side by side
    let best = null; for (const b of inner) for (let i = 0; i + 2 < (b.lots || []).length; i++) { const g = b.lots.slice(i, i + 3); if (g.some(l => l.kind !== 'single' || skip.has(l.id)) || g.some((l, j) => j && Math.abs(g[j - 1].x + g[j - 1].w - l.x) > .1)) continue; const d = dot(centre(g[1].p), up) - dot(S[0].a, up); if (!best || d < best.d) best = { g, d }; }
    if (!best) break; const g = best.g, P = hull(g.flatMap(l => l.p)), u = g[0].u, n = left(u), base = dot(g[0].a, n), m = g[1].x + g[1].w / 2, q = box([0, 0], u, m - 15, m + 15, base + 4, base + 20); g.forEach(l => { skip.add(l.id); l.use = 'kinder'; }); out.greens.push([P]); if (q.every(z => inside(P, z))) out.buildings.push({ r: [q], k: 'public', l: 2, lot: g[1].id }); out.amen = (out.amen || []).concat({ k: 'kindergarten', p: P }); }
  for (let k = 0; k < (o.want ? o.want.play : out.lots.length > 45 ? 1 : 0); k++) { const z = centre(out.outline), p = rim.filter(l => !skip.has(l.id) && l !== bas).sort((a, b) => len(sub(centre(a.p), z)) - len(sub(centre(b.p), z)))[0]; if (p) { skip.add(p.id); p.use = 'play'; out.play.push(centre(p.p)); for (const s of sides(inset(p.p, 3))) for (let t = 0; t < s.L; t += 7) out.trees.push(add(s.a, s.u, t)); } }
  const has = l => out.buildings.some(b => b.lot === l.id && b.k === 'front'), groups = {}; for (const l of out.lots) (groups[l.block.id + '/' + l.group] ||= []).push(l);
  for (const g of Object.values(groups)) { if (g.length === 1) { if (!skip.has(g[0].id)) house(g[0], o, out); continue; }
    const nb = out.buildings.length, nr = out.ridges.length; g.forEach(l => house(l, o, out)); const fr = out.buildings.slice(nb).filter(b => b.k === 'front'); if (g.every(l => has(l) && l.kind !== 'single') && fr.every((b, i) => !i || polyDist(b.r[0], fr[i - 1].r[0]) < .1 && Math.abs(area(b.r[0]) / area(fr[i - 1].r[0]) - 1) < .6)) continue;
    out.buildings.length = nb; out.ridges.length = nr; for (let i = 0; i < g.length; i += 2) { const a = g[i], b = g[i + 1]; a.p = hull([...a.p, ...b.p]); a.w += b.w; a.kind = 'single'; b.gone = 1; house(a, o, out); } }
  out.lots = out.lots.filter(l => !l.gone);
  // land where nothing fits joins the Lot beside it
  for (const l of out.lots) if (!skip.has(l.id) && !has(l)) { const z = out.lots.find(m => m.block === l.block && !skip.has(m.id) && has(m) && !m.gone && (Math.abs(m.x + m.w - l.x) < .1 || Math.abs(l.x + l.w - m.x) < .1)); if (z) { z.p = hull([...z.p, ...l.p]); l.gone = 1; } }
  out.lots = out.lots.filter(l => !l.gone);
  // one tree per Lot, a hedge along the fields
  for (const l of out.lots) if (!skip.has(l.id)) for (let i = 0; i < 12; i++) { const I = inset(l.p, 2.5); if (I.length < 3) break; const r = range(I, l.u), n = left(l.u), v = range(I, n), q = add(add([0, 0], l.u, lerp(r[0], r[1], rnd(o.seed, 'tr', l.id, i))), n, lerp(v[0], v[1], rnd(o.seed, 'ty', l.id, i))); if (inside(I, q) && out.circles.every(c => len(sub(q, c.c)) > c.r + 3) && out.buildings.every(b => b.lot !== l.id || ptDist(q, b.r[0]) > 3.4)) { out.trees.push([...q, 2.3]); break; } }
  if (!o.Q) S.slice(1).forEach(s => { out.hedge.push(half(box(s.a, s.u, 0, s.L, -4, 0), s.a, left(neg(s.u)))); });
}

// ---------- everything ----------
const BASE = { seed: 1, size: 520, street: 15, wide: 21, main: 26, blockL: 100, blockD: 76, vary: 1, garden: 3, depth: 14, gap: 11, gapP: .45, cornerGap: .4, jog: .8, inner: 1, space: 19, st: [4, 5], axisW: 40, pathW: 9, squares: 1 };
const VILLAGE = { street: 8, blockL: 130, lotW: 18, lotD: 28, pairW: 10, rowW: 6.4, lotVary: .13, pairs: .22, rows: 0, flats: 1, bend: 12, vary: 1, siteW: 150, siteH: 118, net: 'loop' };
function generate(opt) {
  const o = { ...BASE, ...(opt.kind === 'village' ? VILLAGE : {}), ...opt }, out = { under: [], streets: [], greenWays: [], blocks: [], lots: [], buildings: [], trees: [], greens: [], squares: [], play: [], basin: [], hedge: [], ridges: [], circles: [], paths: [], o };
  if (o.kind === 'village') village(o, out); else {
    apartmentStreets(o, out); const free = out.blocks.slice(), by = f => free.sort((a, b) => f(a) - f(b));
    if (o.squares && free.length > 8) { by(b => len(sub(centre(b.p), lerpP(out.north.a, out.north.b, .5))) + area(b.p) / 60); special(free.shift(), o, out, 'square'); by(b => len(sub(centre(b.p), lerpP(out.south.a, out.south.b, .2)))); special(free.shift(), o, out, 'public'); }
    for (const b of out.blocks) if (!b.kind) fillBlock(b, o, out);
    for (const s of out.streets) { const n = left(unit(sub(s.p[1], s.p[0]))), L = len(sub(s.p[1], s.p[0])), u = unit(sub(s.p[1], s.p[0])), rows = s.axis ? [-15, -7, 7, 15] : s.path ? [] : s.w >= 20 ? [-7, 7] : s.w >= 14 ? [4.6] : []; if (s.axis) out.greens.push([half(half(s.strip, add(s.p[0], n, -s.w / 2 + 9), n), add(s.p[0], n, s.w / 2 - 9), neg(n))]); if (s.path) out.greens.push([s.strip]);
      for (const y of rows) for (let t = 8; t < L - 6; t += 10) { const q = add(add(s.p[0], u, t), n, y); if (inside(out.outline, q) && out.streets.every(z => z === s || segDist(q, z.p[0], z.p[1]) > z.w / 2 + 1.5)) out.trees.push(q); } }
  }
  const main = out.buildings.filter(b => b.k === 'front' || b.k === 'public'), built = out.buildings.filter(b => b.k !== 'old').reduce((t, b) => t + area(b.r[0]), 0), net = out.blocks.filter(b => b.kind !== 'square').reduce((t, b) => t + area(b.p), 0), all = area(out.outline), front = out.buildings.filter(b => b.k === 'front');
  out.stats = { main: main.length, blocks: out.blocks.length, perBlock: front.length / out.blocks.filter(b => !b.kind).length, perHa: main.length / all * 1e4, cover: built / net, gross: built / all, street: 1 - net / all, floors: front.reduce((t, b) => t + area(b.r[0]) * b.l, 0) / net, lots: out.lots.length, lotArea: out.lots.length ? out.lots.map(l => area(l.p)).sort((a, b) => a - b)[out.lots.length >> 1] : 0, ha: all / 1e4 };
  return out;
}
root.CityCon = { generate, BASE, VILLAGE, area, rnd, polyDist, sides, dot, sub, inside, centre, cutSite, fillBlock, special, village, villageStreets, inset, longest, clean, half, range, hull, box };
if (typeof module !== 'undefined') module.exports = root.CityCon;
})(typeof window !== 'undefined' ? window : globalThis);
