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
  for (const r of S.roads) stroke(r.p, c.street, r.w * s); fill([S.first], c.land); fill(S.edge, c.street); for (const r of S.rings) fill(r, c.street); each(S.streets, c.street);
  const old = S.old; for (const l of old.lots) fill([l.p], c.block); for (const b of old.blocks) if (b.kind) fill([b.p], c.green); path(S.phases.length > 1 ? S.oldRoad : old.road); g.fillStyle = c.street; g.fill('evenodd');
  if (S.phases.length > 1) for (const m of S.mains) if (m.from && !m.fork) stroke([m.p[0], m.p[1]], c.street, 9 * s);
  for (const b of old.blocks) if (b.kind === 'green' || b.kind === 'yard') fill([b.p], c.green); for (const y of old.yards) fill([y.p], c.yard);
  for (const r of S.islands) fill(r, c.green); each(S.greens, c.green); each(S.courts, c.court); each(S.squares, c.square); each(S.plazas, c.plaza); each(S.parks, c.park); each(S.cemeteries, c.cemetery); each(S.water, c.water); each(S.basins, '#b9d0dc');
  if (!bw) { for (const p of S.paths) stroke(p, c.path, 2.4 * s); for (const q of S.play) { g.fillStyle = c.play; g.beginPath(); g.arc(X(q[0]), Y(q[1]), 5 * s, 0, 7); g.fill(); }
    if (opt.lots) for (const l of [...S.lots, ...old.lots]) { path([l.p]); g.strokeStyle = c.lot; g.lineWidth = Math.max(.5, .3 * s); g.stroke(); }
    g.fillStyle = c.tree; if (s > .28) for (const t of S.trees) { g.beginPath(); g.arc(X(t[0]), Y(t[1]), (t[2] || 2.6) * s, 0, 7); g.fill(); } for (const w of S.walls) stroke(w, c.wall, Math.max(.6, .5 * s)); }
  if (mode === 'slant') { // seen from the south at a slant: walls 3.1 m per storey, the roof as a flat top 2.5 m higher
    const list = S.buildings.map(b => ({ b, y: Math.max(...b.r[0].map(q => q[1])) })).sort((a, z) => z.y - a.y), W = { front: ['#a8513f', '#6d2f23'], wing: ['#d29468', '#a5683f'], rear: ['#dfb866', '#b08a3c'], public: ['#5d6d8e', '#39445c'], shed: ['#cdbfa2', '#a39474'], bay: ['#a8513f', '#6d2f23'] };
    for (const { b } of list) { const h = (b.l * 3.1 + (b.k === 'shed' ? 0 : 2.5)) * .75, r = b.r[0], up = r.map(q => [q[0], q[1] + h]), w = W[b.k] || W.rear; r.forEach((q, i) => { const j = (i + 1) % r.length; path([[q, r[j], up[j], up[i]]]); g.fillStyle = w[1]; g.fill(); }); path([up]); g.fillStyle = b.k === 'public' ? w[0] : STO[Math.min(6, b.l)]; g.fill(); g.strokeStyle = 'rgba(50,25,15,.6)'; g.lineWidth = Math.max(.4, .2 * s); g.stroke(); } }
  else for (const b of S.buildings) { let col = c[b.k] || c.rear; if (mode === 'eras') { const e = b.phase === 0 ? 0 : S.phases[b.phase].era === 'Gründerzeit' ? 'g' : 'c'; col = b.k === 'public' ? COL.public : ERA[e][b.k === 'front' ? 0 : 1]; } if (mode === 'storeys') col = STO[Math.min(6, b.l)];
    fill(b.r, col); if (!bw && s > .4) { g.strokeStyle = 'rgba(50,25,15,.55)'; g.lineWidth = Math.max(.4, .22 * s); path(b.r); g.stroke(); } }
  if (opt.districts && S.phases) { g.setLineDash([7, 5]); for (const p of S.phases) if (p.outline) { path([p.outline]); g.strokeStyle = '#b3208a'; g.lineWidth = 1.6; g.stroke(); } path([S.first]); g.stroke(); g.setLineDash([]); }
  const k = opt.barScale || 1, m = 200; g.fillStyle = 'rgba(255,255,255,.85)'; g.fillRect(8 * k, cv.height - 26 * k, m * s + 16 * k, 20 * k); g.fillStyle = '#222'; g.fillRect(16 * k, cv.height - 12 * k, m * s, 2 * k); g.font = `${10 * k}px sans-serif`; g.fillText(m + ' m', 16 * k, cv.height - 15 * k);
}
