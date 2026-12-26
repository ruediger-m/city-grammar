// PROTOTYPE. Draws a plan (generated or real) on a canvas, always in metres.
const STYLES = {
  parts: { land: '#efe9dc', field: '#e6e3c4', street: '#ffffff', green: '#cfdcb4', square: '#e9e2d2', lot: '#a3a884', front: '#8c3f2f', bay: '#8c3f2f', top: '#a9604d', public: '#4c5b78', shed: '#c9b99a', old: '#b3a898', tree: '#8fae72', play: '#e8cf94', basin: '#b9d0dc', hedge: '#8fae72', ridge: '#c98a75' },
  black: { land: '#fff', field: '#fff', street: '#fff', green: null, square: null, lot: null, front: '#1d1d1d', bay: '#1d1d1d', public: '#1d1d1d', shed: '#1d1d1d', old: '#1d1d1d' },
};
function drawPlan(cv, plan, view, opt = {}) {
  const g = cv.getContext('2d'), c = STYLES[opt.style || 'parts'], s = view.s, X = x => (x - view.x) * s + cv.width / 2, Y = y => cv.height / 2 - (y - view.y) * s;
  const path = rings => { g.beginPath(); for (const r of rings) { r.forEach((p, i) => i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1]))); g.closePath(); } };
  const fill = (rings, col) => { if (col) { path(rings); g.fillStyle = col; g.fill('evenodd'); } }, disc = (q, r, col) => { if (col) { g.fillStyle = col; g.beginPath(); g.arc(X(q[0]), Y(q[1]), r * s, 0, 7); g.fill(); } };
  g.fillStyle = c.land; g.fillRect(0, 0, cv.width, cv.height);
  for (const z of plan.under) fill(z.r, c[z.k]);
  for (const r of plan.squares) fill(r, c.square);
  for (const r of plan.greens) fill(r, c.green);
  for (const r of plan.hedge) if (r.length > 2) fill([r], c.hedge);
  for (const w of plan.greenWays) if (opt.style !== 'black') { g.strokeStyle = '#f6f2e8'; g.lineWidth = 3 * s; g.beginPath(); w.p.forEach((p, i) => i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1]))); g.stroke(); }
  if (opt.style !== 'black') { g.strokeStyle = '#f6f2e8'; g.lineWidth = 2.4 * s; for (const w of plan.paths) { g.beginPath(); g.moveTo(X(w[0][0]), Y(w[0][1])); g.lineTo(X(w[1][0]), Y(w[1][1])); g.stroke(); } }
  if (opt.lots && c.lot) { g.strokeStyle = c.lot; g.lineWidth = Math.max(.6, .3 * s); for (const l of plan.lots) { path([l.p]); g.stroke(); } }
  for (const z of plan.circles) disc(z.c, z.r, c.street);
  for (const r of plan.basin) if (r.length > 2) fill([r], c.basin);
  for (const q of plan.play) disc(q, 5, c.play);
  for (const t of plan.trees) disc(t, t[2] || 2.6, c.tree);
  for (const b of plan.buildings) { fill(b.r, c[b.k]); if (opt.style !== 'black') { g.strokeStyle = 'rgba(50,25,15,.55)'; g.lineWidth = Math.max(.5, .22 * s); path(b.r); g.stroke(); } }
  if (c.ridge) { g.strokeStyle = c.ridge; g.lineWidth = Math.max(.5, .3 * s); for (const r of plan.ridges) { g.beginPath(); g.moveTo(X(r[0][0]), Y(r[0][1])); g.lineTo(X(r[1][0]), Y(r[1][1])); g.stroke(); } }
  if (opt.storeys) { g.fillStyle = opt.style === 'black' ? '#fff' : '#fff'; g.font = `600 ${Math.max(7, 6.5 * s)}px system-ui,sans-serif`; g.textAlign = 'center'; g.textBaseline = 'middle'; for (const b of plan.buildings) if (b.k === 'front') { const q = CityPrototype.centre(b.r[0]); g.fillText(b.l, X(q[0]), Y(q[1])); } g.textAlign = 'start'; g.textBaseline = 'alphabetic'; }
  if (opt.bar !== false) { const k = opt.barScale || 1; g.fillStyle = 'rgba(255,255,255,.85)'; g.fillRect(8 * k, cv.height - 26 * k, 100 * s + 16 * k, 20 * k); g.fillStyle = '#222'; g.fillRect(16 * k, cv.height - 12 * k, 100 * s, 2 * k); g.font = `${10 * k}px sans-serif`; g.fillText('100 m', 16 * k, cv.height - 15 * k); }
}
if (typeof module !== 'undefined') module.exports = { drawPlan, STYLES };
