// PROTOTYPE. Draws a plan on a canvas, always in metres.
const STYLES = {
  parts: { land: '#e6ead0', block: '#efe9dc', street: '#ffffff', green: '#cfdcb4', yard: '#c3d2a4', lot: '#b9ad95', wall: '#7a6a58', water: '#a9c7d8', field: '#dfe5c3',
           front: '#8c3f2f', wing: '#cf8a5b', rear: '#e0b45a', public: '#4c5b78', tree: '#8fae72', shed: '#c9b99a' },
  black: { land: '#ffffff', block: '#ffffff', street: '#ffffff', green: '#ffffff', yard: '#ffffff', lot: null, wall: null, water: null, field: '#ffffff',
           front: '#1d1d1d', wing: '#1d1d1d', rear: '#1d1d1d', public: '#1d1d1d', tree: null, shed: '#1d1d1d' },
};
function drawPlan(cv, plan, view, opt = {}) {
  const g = cv.getContext('2d'), c = STYLES[opt.style || 'parts'], s = view.s, X = x => (x - view.x) * s + cv.width / 2, Y = y => cv.height / 2 - (y - view.y) * s;
  const line = p => p.forEach((q, i) => i ? g.lineTo(X(q[0]), Y(q[1])) : g.moveTo(X(q[0]), Y(q[1]))), path = rings => { g.beginPath(); for (const r of rings) { line(r); g.closePath(); } }, fill = (rings, col) => { if (col && rings.length) { path(rings); g.fillStyle = col; g.fill('evenodd'); } };
  g.fillStyle = c.field; g.fillRect(0, 0, cv.width, cv.height); g.lineJoin = 'round';
  fill(plan.outline, c.land); for (const l of plan.lots) fill([l.p], c.block); for (const b of plan.blocks) if (b.kind) fill([b.p], c.green); fill(plan.road, c.street);
  for (const b of plan.blocks) if (b.kind === 'green' || b.kind === 'yard') fill([b.p], c.green); for (const y of plan.yards) fill([y.p], c.yard); for (const w of plan.water) fill([w], c.water);
  if (opt.lots && c.lot) { g.strokeStyle = c.lot; g.lineWidth = Math.max(.6, .25 * s); for (const l of plan.lots) { path([l.p]); g.stroke(); } }
  if (c.tree) { g.fillStyle = c.tree; for (const t of plan.trees) { g.beginPath(); g.arc(X(t[0]), Y(t[1]), (t[2] || 2.6) * s, 0, 7); g.fill(); } }
  if (c.wall) { g.strokeStyle = c.wall; g.lineWidth = Math.max(.8, .5 * s); for (const w of plan.walls) { g.beginPath(); line(w); g.stroke(); } }
  for (const b of plan.buildings) { fill(b.r, c[b.k]); if (opt.style === 'black') continue; g.strokeStyle = 'rgba(50,25,15,.6)'; g.lineWidth = Math.max(.5, .22 * s); path(b.r); g.stroke(); if (b.ridge && s > 1.4) { g.strokeStyle = 'rgba(255,240,220,.6)'; g.lineWidth = Math.max(.5, .2 * s); g.beginPath(); line(b.ridge); g.stroke(); } }
  bar(g, cv, s, opt.barScale || 1);
}
function bar(g, cv, s, k) { const m = 100 * s > cv.width * .6 ? 50 : 100; g.fillStyle = 'rgba(255,255,255,.85)'; g.fillRect(8 * k, cv.height - 26 * k, m * s + 16 * k, 20 * k); g.fillStyle = '#222'; g.fillRect(16 * k, cv.height - 12 * k, m * s, 2 * k); g.font = `${10 * k}px sans-serif`; g.fillText(m + ' m', 16 * k, cv.height - 15 * k); }
