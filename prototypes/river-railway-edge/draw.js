// PROTOTYPE. Draws a mixed Settlement on a canvas, always in metres. mode: parts | eras | storeys | slant | black
const COL = { field: '#dfe5c3', land: '#e6ead0', block: '#efe9dc', street: '#ffffff', court: '#e2dccb', green: '#cfdcb4', square: '#dbe5bd', plaza: '#e9e2d2', park: '#bcd19a', cemetery: '#c9d3b8', yard: '#c3d2a4', water: '#a9c7d8', wall: '#7a6a58', tree: '#8fae72', play: '#e8cf94', path: '#f6f2e8', lot: '#a99e86',
  front: '#8c3f2f', wing: '#cf8a5b', rear: '#e0b45a', public: '#4c5b78', shed: '#c9b99a', bay: '#8c3f2f' };
const ERA = { 0: ['#7d5a3c', '#b99a78'], g: ['#a33a2c', '#d99a86'], c: ['#2f6f8f', '#9cc0cf'] }, STO = ['#ffffff', '#f3dcae', '#eab765', '#d97f3e', '#b4472e', '#7c2333', '#451432'];
function drawMix(cv, S, view, opt = {}) {
  const g = cv.getContext('2d'), s = view.s, mode = opt.mode || 'parts', bw = mode === 'black', X = x => (x - view.x) * s + cv.width / 2, Y = y => cv.height / 2 - (y - view.y) * s, c = bw ? new Proxy({}, { get: (_, k) => ['front', 'wing', 'rear', 'public', 'shed', 'bay'].includes(k) ? '#1d1d1d' : '#ffffff' }) : COL;
  const line = p => p.forEach((q, i) => i ? g.lineTo(X(q[0]), Y(q[1])) : g.moveTo(X(q[0]), Y(q[1]))), path = rs => { g.beginPath(); for (const r of rs) { line(r); g.closePath(); } }, fill = (rs, col) => { if (rs && rs.length) { path(rs); g.fillStyle = col; g.fill('nonzero'); } }, each = (rs, col) => { for (const r of rs) fill([r], col); };
  const stroke = (p, col, w) => { g.strokeStyle = col; g.lineWidth = w; g.beginPath(); line(p); g.stroke(); };
  g.fillStyle = c.field; g.fillRect(0, 0, cv.width, cv.height); g.lineJoin = 'round'; g.lineCap = 'round';
  if (S.o.borough && !bw) { g.fillStyle = '#e4e2da'; g.fillRect(0, 0, cv.width, cv.height); }
  for (const r of S.roads) stroke(r.p, c.street, r.w * s); if (S.ghost) drawGhost(g, S, { fill, each, stroke, path, s, X, Y }, opt.beyond); fill([S.first], c.land); fill(S.edge, c.street); for (const r of S.rings) fill(r, c.street); each(S.streets, c.street);
  const old = S.old; for (const l of old.lots) fill([l.p], c.block); for (const b of old.blocks) if (b.kind) fill([b.p], c.green); path(S.phases.length > 1 ? S.oldRoad : old.road); g.fillStyle = c.street; g.fill('evenodd');
  if (S.phases.length > 1) for (const m of S.mains) if (m.from && !m.fork) stroke([m.p[0], m.p[1]], c.street, 9 * s);
  for (const b of old.blocks) if (b.kind === 'green' || b.kind === 'yard') fill([b.p], c.green); for (const y of old.yards) fill([y.p], c.yard);
  for (const r of S.islands) fill(r, c.green); each(S.greens, c.green); each(S.courts, c.court); each(S.squares, c.square); each(S.plazas, c.plaza); each(S.greens2 || [], c.square); each(S.parks, c.park); each(S.cemeteries, c.cemetery); each(S.water, c.water); each(S.basins, '#b9d0dc');
  if (S.obst && S.obst.length) drawLines(g, S, { fill, stroke, each, path, c, s, bw, X, Y, flat: opt.flat });
  if (!bw) { for (const p of S.paths) stroke(p, c.path, 2.4 * s); if (opt.flat) return; for (const q of S.play) { g.fillStyle = c.play; g.beginPath(); g.arc(X(q[0]), Y(q[1]), 5 * s, 0, 7); g.fill(); }
    if (opt.lots) for (const l of [...S.lots, ...old.lots]) { path([l.p]); g.strokeStyle = c.lot; g.lineWidth = Math.max(.5, .3 * s); g.stroke(); }
    g.fillStyle = c.tree; if (s > .28) for (const t of S.trees) { g.beginPath(); g.arc(X(t[0]), Y(t[1]), (t[2] || 2.6) * s, 0, 7); g.fill(); } for (const w of S.walls) stroke(w, c.wall, Math.max(.6, .5 * s)); }
  if (opt.flat) return;
  if (mode === 'slant') { // seen from the south at a slant: walls 3.1 m per storey, the roof as a flat top 2.5 m higher
    const list = S.buildings.map(b => ({ b, y: Math.max(...b.r[0].map(q => q[1])) })).sort((a, z) => z.y - a.y), W = { front: ['#a8513f', '#6d2f23'], wing: ['#d29468', '#a5683f'], rear: ['#dfb866', '#b08a3c'], public: ['#5d6d8e', '#39445c'], shed: ['#cdbfa2', '#a39474'], bay: ['#a8513f', '#6d2f23'] };
    for (const { b } of list) { const h = (b.l * 3.1 + (b.k === 'shed' ? 0 : 2.5)) * .75, r = b.r[0], up = r.map(q => [q[0], q[1] + h]), w = W[b.k] || W.rear; r.forEach((q, i) => { const j = (i + 1) % r.length; path([[q, r[j], up[j], up[i]]]); g.fillStyle = w[1]; g.fill(); }); path([up]); g.fillStyle = b.k === 'public' ? w[0] : STO[Math.min(6, b.l)]; g.fill(); g.strokeStyle = 'rgba(50,25,15,.6)'; g.lineWidth = Math.max(.4, .2 * s); g.stroke(); } }
  else for (const b of S.buildings) { let col = c[b.k] || c.rear; if (mode === 'eras') { const e = b.phase === 0 ? 0 : S.phases[b.phase].era === 'Gründerzeit' ? 'g' : 'c'; col = b.k === 'public' ? COL.public : ERA[e][b.k === 'front' ? 0 : 1]; } if (mode === 'storeys') col = STO[Math.min(6, b.l)];
    fill(b.r, col); if (!bw && s > .4) { g.strokeStyle = 'rgba(50,25,15,.55)'; g.lineWidth = Math.max(.4, .22 * s); path(b.r); g.stroke(); } }
  if (opt.districts && S.phases) { g.setLineDash([7, 5]); for (const p of S.phases) if (p.outline) { path([p.outline]); g.strokeStyle = '#b3208a'; g.lineWidth = 1.6; g.stroke(); } path([S.first]); g.stroke(); g.setLineDash([]); }
  if (opt.names) { const z = opt.barScale || 1; g.font = `600 ${11 * z}px sans-serif`; g.textAlign = 'center'; for (const t of S.sites) { const x = X(t.p.reduce((a, q) => a + q[0], 0) / t.p.length), y = Y(t.p.reduce((a, q) => a + q[1], 0) / t.p.length), n = t.k === 'churchyard' || t.church ? 'church' : t.k, w = g.measureText(n).width; g.fillStyle = 'rgba(255,255,255,.9)'; g.fillRect(x - w / 2 - 3 * z, y - 8 * z, w + 6 * z, 15 * z); g.fillStyle = '#14233f'; g.fillText(n, x, y + 4 * z); } g.textAlign = 'left'; }
  const k = opt.barScale || 1, m = opt.bar || 200; g.fillStyle = 'rgba(255,255,255,.85)'; g.fillRect(8 * k, cv.height - 26 * k, m * s + 16 * k, 20 * k); g.fillStyle = '#222'; g.fillRect(16 * k, cv.height - 12 * k, m * s, 2 * k); g.font = `${10 * k}px sans-serif`; g.fillText(m + ' m', 16 * k, cv.height - 15 * k);
}

// the river, the railway, what lies beside them and what crosses them
function drawLines(g, S0, { fill, stroke, each, path, c, s, bw, flat }) {
  const old = S0.phases.every(p => p.era === 'Pre-industrial'), S = { ...S0, obst: S0.obst.filter(o => !(old && o.k === 'rail')), bridges: S0.bridges.filter(b => !(old && b.o.k === 'rail')) }; // no railway before the Gründerzeit, only its land
  const W = '#a9c7d8', off = (p, d) => CityObs.beside(p, d);
  for (const o of S.obst) if (o.k === 'river') { if (!bw) { fill(o.body, '#d3dfb4'); if (o.bank === 'quay') fill(o.urban, '#e9e2d2'); } fill(o.quay, c.street); for (const b of S.bridges) if (b.o === o) fill(b.land, c.street); fill(o.real, bw ? '#d5dde2' : W); }
  else { if (!bw) { fill(o.body, '#d9dcc0'); fill(o.quay, c.street); for (const b of S.bridges) if (b.o === o) fill(b.land, c.street); } fill(o.real, bw ? '#eeeeee' : '#cfc7b8'); }
  for (const b of S.bridges) if (b.o.k === 'river') { fill(b.r, '#ffffff'); if (!bw) { path(b.r); g.strokeStyle = '#8a8378'; g.lineWidth = Math.max(.6, .5 * s); g.stroke(); } }
  for (const o of S.obst) if (o.k === 'rail') { const n = o.v.tracks || 2, lift = o.v.level === 'embankment'; if (flat && lift) { for (const b of S.bridges) if (b.o === o) fill(b.r, '#ffffff'); continue; }
    if (S.station && !bw) for (const k of [1, -1]) { const a = off(o.axis, k * 5.8), at = CityObs.nearest(S.station.B, a), u = at.u; g.lineCap = 'butt'; stroke([[at.m[0] - u[0] * 70, at.m[1] - u[1] * 70], [at.m[0] + u[0] * 70, at.m[1] + u[1] * 70]], lift ? '#e9e2d2' : '#efe9dc', 3.4 * s); g.lineCap = 'round'; }
    if (!lift) for (const b of S.bridges) if (b.o === o) fill(b.r, '#ffffff');
    const R = S.obst.find(z => z.k === 'river'); if (R) { const x = CityMix.and(o.real, R.real); if (x.length) { fill(x, '#cfc7b8'); path(x); g.strokeStyle = '#6d665b'; g.lineWidth = Math.max(.8, .6 * s); g.stroke(); } }
    if (lift && !bw) { for (const k of [1, -1]) stroke(off(o.axis, k * o.w / 2), '#8d8471', Math.max(.8, .8 * s)); if (o.v.level === 'embankment') for (const k of [1, -1]) { const a = off(o.axis, k * o.w / 2), b = off(o.axis, k * (o.w / 2 - 6)); for (let i = 1; i < a.length; i++) { const L = Math.hypot(a[i][0] - a[i - 1][0], a[i][1] - a[i - 1][1]), m = Math.max(1, Math.round(L / 7)); for (let q = 0; q < m; q++) { const f = q / m, z = q % 2 ? .5 : 1, p = [0, 1].map(d => a[i - 1][d] + (a[i][d] - a[i - 1][d]) * f), r = [0, 1].map(d => b[i - 1][d] + (b[i][d] - b[i - 1][d]) * f); stroke([r, [0, 1].map(d => r[d] + (p[d] - r[d]) * z)], '#a49a85', Math.max(.4, .35 * s)); } } } }
    for (let i = 0; i < n; i++) stroke(off(o.axis, (i - (n - 1) / 2) * 4.5), '#4f4a42', Math.max(.7, 1.3 * s));
    if (lift) for (const b of S.bridges) if (b.o === o && !bw) { path(b.r); g.setLineDash([3 * s, 2 * s]); g.strokeStyle = '#ffffff'; g.lineWidth = Math.max(1, 1.2 * s); g.stroke(); g.setLineDash([]); } }
}

// what lies outside a Borough, paler the further away it is
function drawGhost(g, S, { fill, each }, how) {
  const G = S.ghost, fade = d => Math.max(0, Math.min(1, 1.12 - d / (G.d * .95)));
  g.save(); g.globalAlpha = .75; fill([G.O], '#f1efe9'); g.globalAlpha = 1;
  for (const b of G.blocks) { g.globalAlpha = fade(b.d); fill([b.p], b.kind ? '#dfe3d2' : '#dcd8cf'); }
  if (how === 'buildings' || S.o.beyond === 'buildings') for (const b of G.buildings) { g.globalAlpha = fade(b.d); fill(b.r, '#bdb6aa'); }
  g.restore();
}
