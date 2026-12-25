// PROTOTYPE. Draws a plan (generated or real) on a canvas, always in metres.
const STYLES = {
  parts: { land:'#efe9dc', street:'#ffffff', court:'#e2dccb', green:'#cfdcb4', square:'#dfe6c6', lot:'#b9ad95',
           front:'#8c3f2f', wing:'#cf8a5b', rear:'#e0b45a', public:'#4c5b78', tree:'#8fae72', shed:'#c9b99a' },
  black: { land:'#ffffff', street:'#ffffff', court:'#ffffff', green:'#ffffff', square:'#ffffff', lot:null,
           front:'#1d1d1d', wing:'#1d1d1d', rear:'#1d1d1d', public:'#1d1d1d', tree:null, shed:'#1d1d1d' },
};
function drawPlan(cv, plan, view, opt = {}) {
  const g = cv.getContext('2d'), c = STYLES[opt.style || 'parts'], s = view.s;
  const X = x => (x - view.x) * s + cv.width / 2, Y = y => cv.height / 2 - (y - view.y) * s;
  const path = rings => { g.beginPath(); for (const r of rings) { r.forEach((p, i) => i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1]))); g.closePath(); } };
  const fill = (rings, col) => { if (col) { path(rings); g.fillStyle = col; g.fill('evenodd'); } };
  g.fillStyle = plan.ground === 'street' ? c.street : c.land; g.fillRect(0, 0, cv.width, cv.height);
  for (const b of plan.blocks || []) fill([b.draw || b.p], b.kind === 'square' ? c.square : c.court);
  for (const r of plan.greens || []) fill(r, c.green);
  g.lineCap = 'butt'; g.lineJoin = 'round'; g.strokeStyle = c.street;
  for (const w of plan.streets || []) { g.lineWidth = w.w * s; g.beginPath(); w.p.forEach((p, i) => i ? g.lineTo(X(p[0]), Y(p[1])) : g.moveTo(X(p[0]), Y(p[1]))); g.stroke(); }
  if (opt.lots && c.lot) { g.strokeStyle = c.lot; g.lineWidth = Math.max(.6, .25 * s); for (const l of plan.lots || []) { path([l.p]); g.stroke(); } }
  if (c.tree) { g.fillStyle = c.tree; for (const t of plan.trees || []) { g.beginPath(); g.arc(X(t[0]), Y(t[1]), (t[2] || 2.6) * s, 0, 7); g.fill(); } }
  for (const b of plan.buildings) {
    fill(b.r, c[b.k]);
    if (opt.style !== 'black') { g.strokeStyle = 'rgba(50,25,15,.55)'; g.lineWidth = Math.max(.5, .22 * s); path(b.r); g.stroke(); }
  }
  // scale bar, 100 m
  if (opt.bar !== false) { const k = opt.barScale || 1; g.fillStyle = 'rgba(255,255,255,.85)'; g.fillRect(8 * k, cv.height - 26 * k, 100 * s + 16 * k, 20 * k); g.fillStyle = '#222'; g.fillRect(16 * k, cv.height - 12 * k, 100 * s, 2 * k); g.font = `${10 * k}px sans-serif`; g.fillText('100 m', 16 * k, cv.height - 15 * k); }
}
if (typeof module !== 'undefined') module.exports = { drawPlan, STYLES };
