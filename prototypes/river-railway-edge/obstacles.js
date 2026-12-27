// PROTOTYPE, throwaway. The river and the railway: lines with a width that are there before the first Phase. All in metres.
(function (root) {
const node = typeof module !== 'undefined', P = root.CityPre || require('./pre-industrial.js');
const { and, or, minus, near, area, rnd, C, toC, fromC, K } = P;
const add = (a, b, k = 1) => [a[0] + b[0] * k, a[1] + b[1] * k], sub = (a, b) => [a[0] - b[0], a[1] - b[1]], dot = (a, b) => a[0] * b[0] + a[1] * b[1], cross = (a, b) => a[0] * b[1] - a[1] * b[0], len = a => Math.hypot(a[0], a[1]);
const unit = a => { const l = len(a) || 1; return [a[0] / l, a[1] / l]; }, left = a => [-a[1], a[0]], neg = a => [-a[0], -a[1]], mix = (a, b, t) => add(a, sub(b, a), t), dirOf = t => [Math.cos(t), Math.sin(t)];
const smooth = (p, n) => { for (; n--;) { const r = [p[0]]; for (let i = 0; i + 1 < p.length; i++) r.push(mix(p[i], p[i + 1], .25), mix(p[i], p[i + 1], .75)); r.push(p[p.length - 1]); p = r; } return p; };
const thin = (p, tol) => { const run = (i, j) => { let k = -1, d = tol; for (let x = i + 1; x < j; x++) { const e = len(sub(near(p[x], p[i], p[j]), p[x])); if (e > d) { d = e; k = x; } } return k < 0 ? [p[i]] : [...run(i, k), ...run(k, j)]; }; return [...run(0, p.length - 1), p[p.length - 1]]; };
// a band of half width h on both sides of a line, with straight corners
const band = (line, h, round) => { const o = new C.ClipperOffset(3, 60), out = new C.Paths(); o.AddPath(toC(line), round ? C.JoinType.jtRound : C.JoinType.jtMiter, C.EndType.etOpenButt); o.Execute(out, h * K); return out.map(fromC); };
// the line itself, moved sideways by h (positive = left of its direction)
const beside = (line, h) => line.map((q, i) => { const a = i ? unit(sub(q, line[i - 1])) : unit(sub(line[1], q)), b = i + 1 < line.length ? unit(sub(line[i + 1], q)) : a, m = unit(add(left(a), left(b))); return add(q, m, h / Math.max(.5, dot(m, left(a)))); });

// k: river | rail. v: angle = where it lies seen from the Centre, dist = from the Centre to its middle, w = width, bend = how far it swings, strip = land between it and the Blocks, pen = how much further away the land behind it counts
function make(S, k, v) {
  const n = dirOf(v.angle), t = left(n), step = v.step || (k === 'river' ? 270 : 700), pts = [], N = Math.ceil(4600 / step), z = i => (rnd(S.o.seed, k, 'bend', i) - .5) * 2 * v.bend; // t runs so that the Centre lies on its left
  for (let i = -N; i <= N; i++) pts.push(add(add(S.center, t, i * step), n, v.dist + (Math.abs(i) < 1 ? 0 : z(i)) + (v.curve || 0) * (i * step / 1000) ** 2));
  const axis = thin(smooth(pts, 3), .4), line = thin(axis, k === 'river' ? 7 : 3), half = v.w / 2 + v.strip, o = { k, v, axis, line, half, w: v.w, strip: v.strip, pen: v.pen, bank: v.bank, n, t, body: band(line, half), real: band(axis, v.w / 2, true) };
  o.far = [...line, add(line[line.length - 1], n, 6000), add(line[0], n, 6000)]; if (area(o.far) < 0) o.far.reverse(); return o;
}
function zones(S) { const c = S.center, B = 4300; let Z = [{ polys: [[[-B, -B], [B, -B], [B, B], [-B, B]].map(q => add(c, q))], pen: 0, key: '' }]; for (const o of S.obst) Z = Z.flatMap(z => [{ polys: minus(minus(z.polys, [o.far]), o.body), pen: z.pen, key: z.key }, { polys: minus(and(z.polys, [o.far]), o.body), pen: z.pen + o.pen, key: z.key + o.k }]).filter(z => z.polys.some(p => area(p) > 1000)); return Z; }
const rayFirst = (c, d, ring) => { let m = 1e9; ring.forEach((a, i) => { const b = ring[(i + 1) % ring.length], e = sub(b, a), den = cross(d, e); if (Math.abs(den) < 1e-9) return; const t = cross(sub(a, c), e) / den, s = cross(sub(a, c), d) / den; if (s >= 0 && s <= 1 && t > .5 && t < m) m = t; }); return m; };
const nearest = (q, line) => { let b = null; for (let i = 1; i < line.length; i++) { const m = near(q, line[i - 1], line[i]), d = len(sub(m, q)); if (!b || d < b.d) b = { d, m, i, u: unit(sub(line[i], line[i - 1])) }; } return b; };

// The way a Main Street takes from its end outwards: straight on, across an obstacle, or along it. Fills m.rest. Returns false if it only joins another one
function route(S, m, cross_ = true) { const ok = way(S, m, cross_); if (!ok) return false; // where it meets another Main Street it joins that one
  const p = [m.p[m.p.length - 1], ...m.rest]; for (let i = 1; i < p.length; i++) { let b = null; const d = sub(p[i], p[i - 1]); for (const z of S.mains) { if (z === m || !z.rest) continue; const w = [...z.p, ...z.rest]; for (let k = 1; k < w.length; k++) { const e = sub(w[k], w[k - 1]), den = cross(d, e); if (Math.abs(den) < 1e-6) { if (len(sub(near(p[i], w[k - 1], w[k]), p[i])) < .5 && (!b || b.t > 1)) b = { t: 1, z, k, w }; continue; } const t = cross(sub(w[k - 1], p[i - 1]), e) / den, s = cross(sub(w[k - 1], p[i - 1]), d) / den; if (t * len(d) > (i > 1 ? .5 : 6) && t <= 1 && s >= 0 && s <= 1 && (!b || t < b.t)) b = { t, z, k, w }; } }
    if (b) { const J = mix(p[i - 1], p[i], b.t); S.cross = S.cross.filter(c => c.m !== m || c.built || passes([...p.slice(0, i), J], c.q)); m.rest = [...p.slice(1, i), J, ...b.w.slice(b.k)]; m.joined = J; m.runs = null; return true; } }
  return true; }
const passes = (p, q) => p.some((a, i) => i && len(sub(near(q, p[i - 1], a), q)) < 6);
function way(S, m, cross_) {
  let q = m.p[m.p.length - 1], d = m.d, L = 0; const out = [], mw = S.mainW; m.stop = null; m.runs = null;
  if (m.along) { const a = m.along; if (follow(S, m, out, q, a.o, a.side, a.turn)) { m.rest = out; return true; } m.rest = [q]; m.stop = q; return false; }
  if (m.via) { out.push(...m.via); if (follow(S, m, out, m.via[m.via.length - 1], m.rail, 1, m.turn)) { m.rest = out; return true; } m.rest = [m.via[0]]; m.stop = m.via[0]; return false; }
  for (let g = 0; g < 6 && L < 3600; g++) {
    let hit = null; for (const o of S.obst) for (const b of o.body) { const t = rayFirst(q, d, b); if (t < 3600 && (!hit || t < hit.t)) hit = { t, o }; }
    for (const o of S.obst) if (o.body.some(b => P.inside(b, add(q, d, 1))) && !(m.past === o)) hit = { t: 0, o }; // it starts right at the bank
    if (!hit) { out.push(add(q, d, 3600)); break; }
    const X = add(q, d, hit.t), o = hit.o, s = nearest(X, o.line), side = dot(sub(X, s.m), left(s.u)) > 0 ? 1 : -1, n = left(s.u).map(v => -v * side), W = 2 * o.half; // side 1 = the Centre's side
    const own = S.cross.find(c => c.m === m && c.o === o), gap = S.cross.filter(c => c.o === o && c.m !== m).every(c => len(sub(c.q, X)) > o.v.every);
    if (cross_ && (own || (gap && dot(d, n) > .55 && !(S.stationNear && S.stationNear(o, X))))) { const e = add(X, n, W + 14); out.push(X, e); if (!own) S.cross.push({ o, m, q: add(X, n, W / 2), n, w: m.w }); L += hit.t + W; q = e; d = unit(add(d, n, .8)); m.past = o; m.after = d; continue; }
    let Y = X; const c = S.cross.filter(c => c.o === o).sort((a, b) => len(sub(a.q, X)) - len(sub(b.q, X)))[0], turn = c && len(sub(c.q, X)) < 700 ? Math.sign(dot(sub(X, c.q), s.u)) || 1 : dot(d, s.u) >= 0 ? 1 : -1;
    { // it would run beside the bank for long before it gets there: turn to the bank at once
      const h = Math.abs(dot(sub(q, X), n)), al = Math.abs(dot(sub(X, q), s.u)); if (g === 0 && h > 1 && h < 120 && al > 1.3 * h) for (const k of [.8, 1.2, 1.7]) { const b = nearest(q, o.line), T = add(add(b.m, b.u, turn * h * k), n, -o.half), v = unit(sub(T, q)); if (rayFirst(q, v, S.O) < 200 || P.inside(S.O, add(q, v, 3))) continue; Y = T; break; } }
    if (!follow(S, m, out, Y, o, side, turn)) { m.rest = [...out, Y]; m.stop = Y; return false; } break;
  }
  m.rest = out; return true;
}
function follow(S, m, out, X, o, side, turn) { // along the bank or the track
  const a = nearest(X, o.line), pos = lengthTo(o.line, a); m.runs = { o, side, turn, pos }; const G = beside(o.line, side * (o.half - Math.min(o.street || 0, S.mainW / 2 - 1) + S.mainW / 2)), g = nearest(X, G); let i = turn > 0 ? g.i : g.i - 1; const p0 = add(g.m, g.u, turn * 22); out.push(p0); for (let L = 0; i >= 0 && i < G.length && L < 3600; i += turn) { if (dot(sub(G[i], p0), g.u) * turn < 5) continue; L += len(sub(G[i], out[out.length - 1])); out.push(G[i]); }
  for (const z of S.obst) if (z !== o) for (let k = 1; k < out.length; k++) { const u = sub(out[k], out[k - 1]), t = rayFirst(out[k - 1], unit(u), z.body[0]); if (t < len(u) && !S.cross.some(c => c.o === z && c.m === m)) { S.cross.push({ o: z, m, q: add(out[k - 1], unit(u), t + z.half), n: unit(u), w: m.w }); break; } }
  return true;
}
const lengthTo = (line, a) => { let L = 0; for (let i = 1; i < a.i; i++) L += len(sub(line[i], line[i - 1])); return L + len(sub(a.m, line[a.i - 1])); };
root.CityObs = { make, zones, route, band, beside, nearest, smooth, thin, lengthTo, rayFirst };
if (node) module.exports = root.CityObs;
})(typeof window !== 'undefined' ? window : globalThis);
