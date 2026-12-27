# PROTOTYPE. Turns one outline with storeys into a 3D building. One kit is one mesh.
extends RefCounted
const Kit = preload("res://kit.gd")
const GF := ["tenements", "rows", "villas"]
const NEW := ["inner_city", "apartments", "village_edge"]

var k: Kit
var look := {}          # detail 0..2, roofs 0..1, see main.gd
var cover: Callable     # (point, own index) -> eaves height of another building there, or 0
var r := RandomNumberGenerator.new()

func pick(w: Array) -> String:  # [name, weight, name, weight ...]
	var t := 0.0
	for i in range(1, w.size(), 2): t += w[i]
	var x := r.randf() * t
	for i in range(0, w.size(), 2):
		x -= w[i + 1]
		if x <= 0: return w[i]
	return w[0]

static func gable_edges(p: PackedVector2Array, edges: Array) -> Dictionary:  # edges across the ridge, which follows the longer side
	var best := 1e9; var dir := Vector2.RIGHT; var short := 0.0
	for e in edges:
		var x0 := 1e9; var x1 := -1e9; var y0 := 1e9; var y1 := -1e9
		for q in p:
			var a: float = q.dot(e.u); var b: float = q.dot(e.n)
			x0 = minf(x0, a); x1 = maxf(x1, a); y0 = minf(y0, b); y1 = maxf(y1, b)
		var s := (x1 - x0) * (y1 - y0)
		if s < best - 0.5:
			best = s; dir = e.u if x1 - x0 >= y1 - y0 else e.n; short = minf(x1 - x0, y1 - y0)
	var g := {}
	for e in edges:
		if absf(e.u.dot(dir)) < 0.6 and e.L > short * 0.45: g[e] = true
	return {"g": g, "dir": dir, "short": short}

# ---- what a building of each kind looks like
func style(b: Dictionary) -> Dictionary:
	var kind: String = b.kind; var l: int = b.l; var part: String = b.k
	var s := {"sh": 2.8, "gf": 2.8, "base": 0.0, "plinth": 0.4, "win": Vector2(1.0, 1.4), "sill": 0.85, "axis": 2.5, "roof": "gable", "tan": 1.0, "over": 0.35, "roofm": "roof_red",
		"wall": "wall_cream", "wall2": "", "timber": false, "cornice": 0.0, "bands": false, "shutters": false, "dormers": 0, "chimneys": 1, "door": Vector2(1.1, 2.1), "trim": "trim_light", "frame": "frame_white", "balcony": "", "bay": false, "gate": false, "shop": false, "glassdoor": false, "parapet": 0.0, "setback": false}
	if part == "shed":
		s.merge({"sh": 2.3, "gf": 2.3, "win": Vector2.ZERO, "wall": "wood_grey" if r.randf() < .5 else "wood_brown", "roof": "gable", "tan": .6, "chimneys": 0, "plinth": 0.0, "roofm": pick(["roof_brown", 1, "roof_red", 1]), "door": Vector2(1.6, 1.9)}, true)
		if kind in NEW: s.merge({"roof": "flat", "wall": "wall_white", "sh": 2.8, "gf": 2.8, "parapet": .15, "roofm": "roof_green", "door": Vector2(2.4, 2.1)}, true)
		return s
	if kind in ["village", "town"]:
		var town := kind == "town"
		s.merge({"sh": 2.5, "gf": 2.6 if not town else 2.9, "base": .35, "win": Vector2(.9, 1.25), "sill": .75, "axis": 1.9, "tan": 1.2 if town else 1.05, "over": .35, "plinth": .55, "door": Vector2(1.1, 2.0)}, true)
		s.roofm = pick(["roof_red", 5, "roof_redbrown", 4, "roof_brown", 2])
		s.wall = pick(["wall_cream", 4, "wall_white", 3, "wall_ochre", 2, "wall_sand", 2, "wall_rose", 1])
		if r.randf() < (.6 if town else .5): s.timber = true; s.wall2 = pick(["wall_white", 4, "wall_cream", 4, "wall_ochre", 2])
		s.shutters = r.randf() < .45
		s.dormers = 1 if town and r.randf() < .4 else 0
		if part in ["rear", "wing"]:  # barns and stables
			s.merge({"win": Vector2(.7, .6), "sill": 1.2, "axis": 4.0, "sh": 3.0 if part == "wing" else 4.4, "gf": 3.0 if part == "wing" else 4.4, "chimneys": 0, "barn": part == "rear", "shutters": false, "dormers": 0, "door": Vector2(3.2, 3.2) if part == "rear" else Vector2(1.3, 2.0)}, true)
			s.wall = pick(["stone", 3, "wall_sand", 2, "wood_brown", 3]); s.wall2 = ""; s.timber = s.wall != "wood_brown" and r.randf() < .5
			if s.timber: s.wall2 = s.wall if s.wall != "stone" else "wall_sand"
	elif kind in GF:
		s.merge({"sh": 3.5, "gf": 3.9, "base": .9, "plinth": .9, "win": Vector2(1.15, 2.1), "sill": .75, "axis": 2.7, "over": .3, "door": Vector2(1.5, 2.9), "cornice": .45, "bands": true, "trim": "trim_stone" if r.randf() < .4 else "trim_light", "roof": "ridge", "roofm": pick(["roof_slate", 3, "roof_redbrown", 3, "roof_red", 2, "roof_brown", 1])}, true)
		s.wall = pick(["wall_ochre", 4, "wall_sand", 4, "wall_cream", 3, "wall_brick", 3, "wall_rose", 2, "wall_grey", 2, "wall_green", 1])
		s.wall2 = s.wall if r.randf() < .5 else ""
		if s.wall2 != "": s.wall = "stone" if s.wall2 != "wall_brick" else "trim_stone"
		s.dormers = 2; s.bay = r.randf() < .35; s.gate = kind == "tenements"
		s.roof = ["ridge", "mansard", "berlin"][[0, 1, 1, 2][r.randi() % 4]] if look.roofs > 0 else "ridge"
		s.tan = .75
		if kind == "rows": s.merge({"sh": 3.4, "gf": 3.6, "axis": 2.5, "win": Vector2(1.1, 2.0), "gate": false, "wall": pick(["wall_cream", 3, "wall_brick", 3, "wall_white", 2, "wall_ochre", 2, "wall_rose", 2, "wall_blue", 1, "wall_green", 1]), "wall2": "", "bay": r.randf() < .3}, true)
		if kind == "rows" and s.roof == "berlin": s.roof = "ridge"
		if kind == "villas": s.merge({"sh": 3.6, "gf": 3.7, "roof": "hip" if look.roofs == 0 or r.randf() < .5 else "mansard", "tan": .9, "over": .5, "wall2": "", "bay": true, "cornice": .3, "gate": false}, true)
		if part != "front":
			s.merge({"roof": "gable", "tan": .32, "wall": pick(["wall_sand", 3, "wall_grey", 2, "wall_brick", 3]), "wall2": "", "cornice": 0.0, "bands": false, "dormers": 0, "bay": false, "gate": false, "base": .5, "plinth": .5, "win": Vector2(1.0, 1.8), "roofm": "roof_tar", "over": .15}, true)
	else:
		s.merge({"sh": 3.0, "gf": 3.1, "base": .15, "plinth": 0.0, "win": Vector2(1.3, 2.25), "sill": .15, "axis": 3.1, "roof": "flat", "roofm": pick(["roof_green", 4, "roof_gravel", 1]), "chimneys": 0, "parapet": .45, "setback": l >= 4 and r.randf() < .55, "frame": pick(["frame_dark", 3, "frame_white", 1]), "balcony": "yard", "door": Vector2(1.6, 2.3), "trim": "frame_dark"}, true)
		s.wall = pick(["wall_white", 6, "wall_cream", 2, "wall_sand", 2, "wall_brick", 2, "wall_grey", 2, "wall_ochre", 1])
		if kind == "inner_city": s.merge({"gf": 4.2, "shop": true}, true)
		if kind == "village_edge":
			s.merge({"sh": 2.8, "gf": 2.9, "roof": "gable", "tan": .75, "over": .5, "parapet": 0.0, "setback": false, "roofm": pick(["roof_anthracite", 4, "roof_red", 4, "roof_brown", 2]), "wall": pick(["wall_white", 6, "wall_cream", 3, "wall_grey", 1, "wall_ochre", 1, "wall_sand", 1, "wood_brown", 1, "wall_blue", .6]), "axis": 3.0, "win": Vector2(1.3, 1.4), "sill": .8, "balcony": "", "glassdoor": true, "solar": r.randf() < .5, "chimneys": 1, "door": Vector2(1.2, 2.2)}, true)
			if l >= 3: s.balcony = "yard"
			if part in ["garage", "wing"]: s.merge({"roof": "flat", "roofm": "roof_green", "solar": false, "parapet": .15, "win": Vector2.ZERO, "door": Vector2(2.5, 2.1), "chimneys": 0, "over": 0.0}, true)
	if part == "public":
		if kind == "town": s.merge({"wall": "wall_rose", "wall2": "", "timber": false, "sh": 3.6, "gf": 4.0, "win": Vector2(1.1, 1.9), "roof": "hip", "turret": true, "dormers": 1}, true)
		elif b.phase == 1: s.merge({"sh": 4.2, "gf": 4.4, "base": 1.0, "plinth": 1.0, "win": Vector2(1.5, 2.6), "axis": 3.0, "roof": "hip", "tan": .8, "roofm": "roof_slate", "wall": pick(["wall_brick", 2, "wall_sand", 1]), "wall2": "", "trim": "trim_stone", "cornice": .5, "bands": true, "door": Vector2(2.4, 3.4), "chimneys": 2, "dormers": 0}, true)
		if b.phase == 1 and l == 1: s.merge({"gf": 8.5, "win": Vector2(2.4, 4.5), "sill": 2.5, "axis": 4.5, "door": Vector2(4, 4.5)}, true)
	return s

func height(b: Dictionary, s: Dictionary) -> float: return s.base + s.gf + s.sh * (b.l - 1) + (.6 if b.kind == "tenements" and s.cornice > 0 else 0.0)

# ---- one building
func build(b: Dictionary, s: Dictionary, idx: int) -> void:
	var p: PackedVector2Array = b.p; var E := Kit.edges_of(p); var ea := height(b, s); var d: int = look.detail
	var ridge := gable_edges(p, E)
	for i in E.size():
		var e: Kit.Edge = E[i]; var c := 0
		for t in [.15, .5, .85]:
			if cover.call(e.at(e.L * t, .4), idx) > 2.0: c += 1
		e.party = c == 3; e.street = b.f[i] < 17 and not e.party
	set_roof(E, s, ridge, b)
	var flat: bool = s.roof == "flat"; var parts := [] if flat else Kit.make_parts(p, E)
	for e: Kit.Edge in E: facade(e, b, s, ea, parts, idx, E)
	if flat: flat_roof(p, E, b, s, ea, idx)
	else:
		k.roof(parts, ea, .14 if d > 0 and not look.get("far", false) else 0.0, "roof_edge")
		if d > 0: extras(E, p, b, s, ea, parts, ridge)
		if b.k == "public" and b.phase == 1: grand(E, b, s, ea, parts, ridge)

func grand(E: Array, b: Dictionary, s: Dictionary, ea: float, parts: Array, ridge: Dictionary) -> void:  # public buildings of the Gründerzeit
	var e: Kit.Edge = null
	for x: Kit.Edge in E: if not x.party and (e == null or (x.street and not e.street) or (x.street == e.street and x.L > e.L)): e = x
	if e == null or e.L < 14: return
	if b.l == 1:  # market hall: a raised strip of windows along the ridge
		var c := Vector2.ZERO; var dir: Vector2 = ridge.dir
		for q in b.p: c += q / b.p.size()
		var hl := 0.0
		for q in b.p: hl = maxf(hl, absf((q - c).dot(dir)))
		hl *= .62; var o := dir.orthogonal() * 3.2; var q := PackedVector2Array([c - dir * hl - o, c + dir * hl - o, c + dir * hl + o, c - dir * hl + o])
		if Kit.area(q) < 0: q.reverse()
		var h := ea + minf(5.0, Kit.roof_h(parts, c + o)); var F := mass(q, h - 1.5, h + 2.4, .55, "trim_stone", s.roofm, .4)
		if look.windows > 0: for g: Kit.Edge in F: for i in int(g.L / 2.2): k.quad(g, "glass", g.L * (i + .5) / int(g.L / 2.2) - .85, g.L * (i + .5) / int(g.L / 2.2) + .85, h + .5, h + 2.0, .04)
	var w := clampf(e.L * .26, 7, 13); var c := e.L / 2; var h1 := ea + 1.0; var D := minf((1.0 + w * .45) / s.tan + .6, ridge.short * .5)
	var F := mass(PackedVector2Array([e.at(c - w / 2, .9), e.at(c + w / 2, .9), e.at(c + w / 2, -D), e.at(c - w / 2, -D)]), -.5, h1, .9, s.wall, s.roofm, .25, [0, 2])
	if look.windows == 0: return
	var g: Kit.Edge = F[0]; var n := maxi(3, roundi(w / 3.2)); if n % 2 == 0: n -= 1
	var y: float = s.base
	for l in b.l:
		for i in n:
			var x := g.L * (i + .5) / n; var door: bool = l == 0 and i == n / 2; var ww: Vector2 = s.door if door else s.win; var y0: float = .05 if door else y + s.sill
			if ww.x > g.L / n - .4: ww.x = g.L / n - .4
			window(g, [x - ww.x / 2, x + ww.x / 2, y0, y0 + ww.y, "door" if door else "win", l, i], s, "gable" if not door else "door")
		y += s.gf if l == 0 else s.sh
	if look.detail > 0: k.box(g, s.trim, -.1, g.L + .1, h1 - .5, h1, 0, .3)

func set_roof(E: Array, s: Dictionary, ridge: Dictionary, b: Dictionary) -> void:
	var long_party := false
	for e in E: if e.party and not ridge.g.has(e) and e.L > ridge.short * .9: long_party = true
	var wide: bool = b.k == "public" and b.phase == 1 and ridge.short > 17
	var small: bool = b.kind in ["village", "town"] and (b.p.size() == 3 or ridge.g.is_empty() and Kit.area(b.p) < 90)
	if small: s.tan = .65; s.dormers = 0
	if b.k == "rear" and ridge.short > 13: s.tan = minf(s.tan, .8)
	for e: Kit.Edge in E:
		var t: float = s.tan; e.over = s.over if not e.party else 0.0; var m: String = s.roofm
		match s.roof:
			"gable":
				if ridge.g.has(e) or (e.party and b.k in ["wing", "rear"]) or (long_party and e.L < ridge.short * .9): e.over = 0.0 if e.party else minf(s.over, .22); continue
				e.planes = [[t, 0.0]]; e.mats = [m]
			"hip":
				e.planes = [[t, 0.0]]; e.mats = [m]
				if wide: e.planes = [[t, 0.0], [.05, 5.0]]; e.mats = [m, "roof_tin"]  # nearly flat on top
			"ridge":
				if e.party: continue
				e.planes = [[t, 0.0]]; e.mats = [m]
			"mansard":
				if e.party: continue
				e.planes = [[2.6, 0.0], [.42, 2.45]]; e.mats = [m, "roof_tin" if m == "roof_slate" else m]; e.over = .12
			"berlin":
				if e.party: continue
				if e.street: e.planes = [[1.7, 0.0], [.12, 2.7]]; e.mats = [m, "roof_tar"]; e.over = .2
				else: e.planes = [[.16, 0.9]]; e.mats = ["roof_tar"]; e.over = .15
	if E.all(func(e): return e.planes.is_empty()):
		for e in E: e.planes = [[.3, 0.0]]; e.mats = [s.roofm]

func flat_roof(p: PackedVector2Array, E: Array, b: Dictionary, s: Dictionary, ea: float, idx: int) -> void:
	k.level(s.roofm, p, ea)
	if s.parapet > 0:
		for e: Kit.Edge in E: k.box(e, s.trim if b.kind in NEW and look.detail > 0 else (s.wall2 if s.wall2 != "" else s.wall), 0, e.L, ea - .02, ea + s.parapet, -.3, .04 if look.detail > 0 else 0.0, false)
		if look.detail > 0:
			for e: Kit.Edge in E: k.face(s.wall, PackedVector3Array([e.pt(e.L, ea, -.3), e.pt(0, ea, -.3), e.pt(0, ea + s.parapet, -.3), e.pt(e.L, ea + s.parapet, -.3)]))
	if not s.setback: return
	var q := p
	if Kit.split(p).size() > 1: return
	for e: Kit.Edge in E: q = Kit.clip(q, -e.n.x, -e.n.y, e.n.dot(e.a) - (0.0 if e.party else 2.2))
	if q.size() < 3 or Kit.area(q) < 50: return
	var F := Kit.edges_of(q); var top := ea + 3.0
	for e: Kit.Edge in F:
		var h := []; var n := int(e.L / 2.6)
		if look.windows > 0 and cover.call(e.at(e.L / 2, .4), idx) < ea + 1:
			for i in n: h.append([e.L * (i + .5) / n - .95, e.L * (i + .5) / n + .95, ea + .15, ea + 2.5])
		k.wall(e, "wall_white" if s.wall != "wall_white" else "wall_grey", ea, top, h if look.windows > 1 else [])
		for z in h: window(e, z, s, "plain")
		if look.detail > 0: k.box(e, s.trim, 0, e.L, top - .02, top + .3, -.3, .5)
	k.level(s.roofm if s.roofm == "roof_gravel" else "roof_gravel", q, top + .05)

# ---- walls, windows and what sits on them
func facade(e: Kit.Edge, b: Dictionary, s: Dictionary, ea: float, parts: Array, idx: int, E: Array) -> void:
	var d: int = look.detail; var old: bool = b.kind in ["village", "town"]; var up: String = s.wall2 if s.wall2 != "" else s.wall
	var fire := e.party and not old; var low: String = "firewall" if fire else s.wall; if fire: up = "firewall"
	var holes := []; var n := maxi(1, roundi((e.L - .5) / s.axis)) if e.L > 1.7 else 0; var step := e.L / maxi(n, 1); var floors := []
	var h: float = s.base
	for l in b.l:
		floors.append(h); h += s.gf if l == 0 else s.sh
	pass
	var door_at := -1; var door_edge := false
	if n > 0 and not e.party:
		var cand: Kit.Edge = null  # the door goes to the longest street side, or the longest free side
		for x: Kit.Edge in E:
			if not x.party and (cand == null or (x.street and not cand.street) or (x.street == cand.street and x.L > cand.L + .5)): cand = x
		door_edge = cand == e; door_at = n / 2 if door_edge else -1
		if s.get("barn", false) and door_edge: door_at = n / 2
	if n > 0 and look.windows > 0 and not (e.party and fire and d == 0):
		for l in b.l:
			for i in n:
				var c := step * (i + .5); var w: Vector2 = s.win; var sill: float = s.sill; var kind := "win"
				if l == 0 and i == door_at:
					w = s.door; sill = -s.base + .05; kind = "door"
				elif l == 0 and s.shop and e.street: w = Vector2(minf(step - .5, 2.8), 3.0); sill = .3; kind = "shop"
				elif l == 0 and s.gate and e.street and door_edge and i == door_at + 1 and i < n: w = Vector2(2.3, 3.0); sill = -s.base + .05; kind = "gate"
				elif w.x <= 0: continue
				elif s.glassdoor and l == 0 and not e.street and e.L > 7: w = Vector2(2.2, 2.2); sill = .1
				elif b.kind in NEW and b.kind != "village_edge" and not e.street and l > 0 and i % 2 == 0: w = Vector2(2.2, 2.3); sill = .1
				elif b.kind in ["apartments", "inner_city"] and (l + i) % 3 == 0: w = Vector2(1.9, 2.25)
				w.x = minf(w.x, step - .35)
				if w.x < .45: continue
				if b.kind in ["apartments", "inner_city"] and kind == "win" and l % 2 == 1: c += .3 if step > w.x + 1.1 else 0.0
				var y: float = floors[l] + sill
				if cover.call(e.at(c, .5), idx) > y + .3 or cover.call(e.at(c - w.x / 2, .5), idx) > y + .3 or cover.call(e.at(c + w.x / 2, .5), idx) > y + .3: continue
				holes.append([c - w.x / 2, c + w.x / 2, y, y + w.y, kind, l, i])
	# walls, by material
	var pl: float = s.plinth; var mid: float = s.base + s.gf if up != low else ea; var cut := holes if look.windows > 1 else []
	if d > 0 and pl > 0: k.wall(e, "plinth", -.5, pl, cut)
	k.wall(e, low, pl if d > 0 and pl > 0 else -.5, mid, cut); k.wall(e, up, mid, ea, cut)
	if e.planes.size() == 1 and e.planes[0][1] > 0: k.wall(e, up, ea, ea + e.planes[0][1])  # the roof starts above the storeys
	var prof := []
	if e.planes.is_empty() and not parts.is_empty():
		for q: Kit.Part in parts:
			for g in q.gables:
				if g[0] == e:
					var f := Kit.profile(q, e, g[1], g[2]); prof.append(f); k.flat(e, up, f, ea, 0)
	if s.timber and d > 0 and not e.party: timber(e, holes, floors, s, ea, prof, b.l)
	for z in holes: window(e, z, s, z[4])
	# windows in the gable
	if not prof.is_empty() and look.windows > 0 and not e.party and s.win.x > 0 and b.k != "shed" and e.L > 4:
		for f: PackedVector2Array in prof:
			var top := 0.0; var c := 0.0
			for q in f: if q.y > top: top = q.y; c = q.x
			for y in ([.9, .9 + s.sh] if top > 6 else [.7]):
				var w: Vector2 = s.win if not GF.has(b.kind) and not NEW.has(b.kind) else Vector2(1.0, 1.3)
				if s.get("barn", false): w = Vector2(1.0, 1.2)
				if y + w.y > top - .5: continue
				var room := 2.0 if y < 1 and top > 3.6 and not s.get("barn", false) else 1.0
				for m in ([-1.0, 1.0] if room > 1 else [0.0]):
					var x: float = c + m * (.65 + w.x / 2)
					if [Vector2(x - w.x / 2, y + w.y), Vector2(x + w.x / 2, y + w.y)].all(func(v): return Geometry2D.is_point_in_polygon(v + Vector2(0, .3), f)): window(e, [x - w.x / 2, x + w.x / 2, ea + y, ea + y + w.y, "win", 9, 0], s, "gable")
	if d == 0 or e.party: return
	var fine: bool = e.street and b.k in ["front", "public"] or b.kind == "villas"
	if s.cornice > 0 and fine:
		k.box(e, s.trim, 0, e.L, ea - .45, ea - .02, 0, s.cornice)
		if d > 1: k.box(e, s.trim, 0, e.L, ea - 1.0, ea - .85, 0, .12); teeth(e, s.trim, ea - .45)
	if s.bands and fine:
		for l in range(1, b.l):
			if l == 1 or d > 1: k.box(e, s.trim, 0, e.L, floors[l] - .12, floors[l] + (.14 if l == 1 else .04), 0, .14 if l == 1 else .09)
	if s.wall2 != "" and d > 1 and GF.has(b.kind) and fine:  # grooves in the ground floor
		for i in range(1, 6): k.box(e, "trim_stone", 0, e.L, pl + (s.gf - .4) * i / 6.0, pl + (s.gf - .4) * i / 6.0 + .05, 0, .03)
	if s.bay and fine and e.L > 7 and b.l > 1 and (b.kind != "villas" or door_edge): bay(e, b, s, floors, ea, n, step, up)
	if s.balcony == "yard" and not e.street and e.L > 9 or (s.balcony == "yard" and e.street and b.kind == "apartments" and e.L > 14 and r.randf() < .25):
		for z in holes:
			if z[4] == "win" and z[5] > 0 and z[6] % 2 == 0 and z[1] - z[0] > 1.0: balcony(e, (z[0] + z[1]) / 2, z[2] - .1, minf(3.2, step * 1.3), 1.5, b.kind)
	if GF.has(b.kind) and fine and not s.bay and b.l > 2 and e.L > 14 and r.randf() < .45:
		for z in holes:
			if z[4] == "win" and z[5] in [1, 2] and z[6] in [1, n - 2]: balcony(e, (z[0] + z[1]) / 2, z[2] - .75, 2.2, 1.0, b.kind)

func teeth(e: Kit.Edge, m: String, h: float) -> void:
	var n := int(e.L / .9)
	for i in n: k.box(e, m, e.L * (i + .5) / n - .12, e.L * (i + .5) / n + .12, h - .3, h, 0, .28)

func window(e: Kit.Edge, z: Array, s: Dictionary, kind: String) -> void:
	var d: int = look.detail; var t0: float = z[0]; var t1: float = z[1]; var h0: float = z[2]; var h1: float = z[3]
	var pane := "glass"
	if kind == "door": pane = "door"
	elif kind == "gate": pane = "door"
	var deep: bool = look.windows > 1 and kind != "gable" and not look.get("far", false)
	if d == 0 and not deep:
		k.quad(e, pane, t0, t1, h0, h1, .03); return
	if look.get("far", false) and not e.street and z.size() > 5 and z[5] < 9:  # towards the yard: only a pane
		k.quad(e, pane, t0 + .06, t1 - .06, h0 + .06, h1 - .06, .05); return
	if look.get("far", false):  # towards the street: one frame and one pane
		var x := .07 if s.trim != "frame_dark" else .04
		k.quad(e, s.trim if s.cornice > 0 else s.frame, t0 - x, t1 + x, h0 - x, h1 + x, .04); k.quad(e, pane, t0 + .1, t1 - .1, h0 + .1, h1 - .1, .09); return
	var o := .05; var f := .09
	if deep:
		var g := .2; var m: String = s.trim if s.cornice > 0 or s.trim == "frame_dark" else s.frame; o = -g + .03
		k.face(m, PackedVector3Array([e.pt(t0, h0, 0), e.pt(t0, h0, -g), e.pt(t0, h1, -g), e.pt(t0, h1, 0)]))
		k.face(m, PackedVector3Array([e.pt(t1, h0, -g), e.pt(t1, h0, 0), e.pt(t1, h1, 0), e.pt(t1, h1, -g)]))
		k.face(m, PackedVector3Array([e.pt(t0, h0, 0), e.pt(t1, h0, 0), e.pt(t1, h0, -g), e.pt(t0, h0, -g)]))
		k.face(m, PackedVector3Array([e.pt(t0, h1, -g), e.pt(t1, h1, -g), e.pt(t1, h1, 0), e.pt(t0, h1, 0)]))
		k.quad(e, s.frame if kind != "door" and kind != "gate" else "door", t0, t1, h0, h1, -g)
	elif kind != "door" and kind != "gate":
		var m: String = s.trim if s.cornice > 0 else s.frame; var x := .16 if s.cornice > 0 else .07
		k.quad(e, m, t0 - x, t1 + x, h0 - x, h1 + x, .03)
	if kind == "door" or kind == "gate":
		if not deep: k.quad(e, s.trim, t0 - .14, t1 + .14, h0, h1 + .14, .03)
		var oh := h1 - (h1 - h0) * .22
		k.quad(e, pane, t0 + f, t1 - f, h0, oh, o); k.quad(e, "glass" if kind == "door" else pane, t0 + f, t1 - f, oh + .06, h1 - f, o)
	else:
		var w := t1 - t0; var c := (t0 + t1) / 2; var tall: bool = h1 - h0 > 1.7 and s.cornice > 0; var hm := h0 + (h1 - h0) * .7 if tall else h1 - f; var b := .035
		if s.cornice == 0 and s.trim == "frame_dark" and w < 1.7: k.quad(e, pane, t0 + f, t1 - f, h0 + f, h1 - f, o)
		else:
			k.quad(e, pane, t0 + f, c - b, h0 + f, hm, o); k.quad(e, pane, c + b, t1 - f, h0 + f, hm, o)
			if tall: k.quad(e, pane, t0 + f, c - b, hm + .08, h1 - f, o); k.quad(e, pane, c + b, t1 - f, hm + .08, h1 - f, o)
	if d > 1 and kind == "win":
		if s.cornice > 0 and e.street:
			k.box(e, s.trim, t0 - .2, t1 + .2, h0 - .14, h0, 0, .16)
			for x in [t0 - .17, t1]: k.box(e, s.trim, x, x + .17, h0, h1, 0, .07, false)
			k.box(e, s.trim, t0 - .25, t1 + .25, h1, h1 + .2, 0, .14)
			if z[5] == 1:  # a small gable over the first upper floor
				k.flat(e, s.trim, PackedVector2Array([Vector2(t0 - .3, h1 + .2), Vector2(t1 + .3, h1 + .2), Vector2((t0 + t1) / 2, h1 + .6)]), 0, .1)
		elif s.trim != "frame_dark": k.box(e, s.trim, t0 - .08, t1 + .08, h0 - .08, h0, 0, .1)
	if s.shutters and kind == "win" and t1 - t0 < 1.2 and not s.timber:
		var x := (t1 - t0) / 2; k.quad(e, "shutter", t0 - x - .02, t0 - .05, h0, h1, .06); k.quad(e, "shutter", t1 + .05, t1 + x + .02, h0, h1, .06)

func timber(e: Kit.Edge, holes: Array, floors: Array, s: Dictionary, ea: float, prof: Array, storeys: int) -> void:
	var o := .035; var y0: float = s.base + s.gf if storeys > 1 or s.get("barn", false) == false else s.base + 1.2
	if storeys == 1: y0 = s.plinth + .05
	var box := PackedVector2Array([Vector2(0, y0), Vector2(e.L, y0), Vector2(e.L, ea), Vector2(0, ea)]); var at := [.1, e.L - .1]
	for z in holes:
		if z[3] > y0 + .5 and z[5] == storeys - 1: at.append(z[0] - .12); at.append(z[1] + .12)
	at.sort(); var x := 0
	while x < at.size() - 1:  # one more post in wide gaps
		var gap: float = at[x + 1] - at[x]
		if gap > 1.9: at.insert(x + 1, at[x] + gap / 2)
		x += 1
	for t in at: k.beam(e, "timber", Vector2(t, y0), Vector2(t, ea), .17, 0, o, box)
	for l in range(0 if storeys == 1 else 1, storeys):
		var a: float = maxf(floors[l], y0); var c: float = floors[l + 1] if l + 1 < storeys else ea
		k.beam(e, "timber", Vector2(0, a + .1), Vector2(e.L, a + .1), .22, 0, o + .004, box); k.beam(e, "timber", Vector2(0, c - .1), Vector2(e.L, c - .1), .18, 0, o + .004, box)
		var rail: float = floors[l] + s.sill - .08
		for q in at.size() - 1:
			var t0: float = at[q]; var t1: float = at[q + 1]; var win := false
			for z in holes: if z[5] == l and z[0] < (t0 + t1) / 2 and z[1] > (t0 + t1) / 2: win = true
			if not holes.any(func(z): return z[5] == l and z[4] == "door" and z[0] < (t0 + t1) / 2 and z[1] > (t0 + t1) / 2): k.beam(e, "timber", Vector2(t0, rail), Vector2(t1, rail), .13, 0, o + .002)
			if not win and (q == 0 or q == at.size() - 2): k.beam(e, "timber", Vector2(t0 if q == 0 else t1, c - .2), Vector2(t1 if q == 0 else t0, a + .2), .15, 0, o + .001)
	for f: PackedVector2Array in prof:
		var top := 0.0; var m := 0.0
		for q in f: if q.y > top: top = q.y; m = q.x
		for y in [.08, 1.0, 2.3, 3.6, 4.9]: if y < top - .4: k.beam(e, "timber", Vector2(0, y), Vector2(e.L, y), .17, ea, o, f)
		for t in range(-6, 7): k.beam(e, "timber", Vector2(m + t * 1.25 + .0, 0), Vector2(m + t * 1.25, 9), .15, ea, o + .003, f)
		for g in f.size():  # along the edge of the roof
			var a := f[g]; var b := f[(g + 1) % f.size()]
			if absf(a.y - b.y) > .5: k.beam(e, "timber", a, b, .36, ea, o + .005, f)

func bay(e: Kit.Edge, b: Dictionary, s: Dictionary, floors: Array, ea: float, n: int, step: float, up: String) -> void:
	var i := (n / 2 - 1) if n < 5 else 1; var c := step * (i + .5); var w := minf(1.45, step * .55); var y0: float = floors[1] - .25; var y1 := ea - .5 if b.l > 2 else ea - .3; var o := 1.0
	for t in ([c, e.L - c] if e.L > 15 else [c]):
		var A := e.at(t - w, 0); var B := e.at(t + w, 0); var q := PackedVector2Array([A, A + e.n * o, B + e.n * o, B]); q.reverse()
		q = PackedVector2Array([e.at(t - w, 0), e.at(t - w + .35, o), e.at(t + w - .35, o), e.at(t + w, 0)])
		for j in 3:
			var g := Kit.Edge.new(q[j], q[j + 1]); var hs := []; var ww := .5 if j != 1 else .85
			for l in range(1, b.l):
				var y: float = floors[l] + s.sill
				if y + s.win.y < y1: hs.append([g.L / 2 - minf(ww, g.L / 2 - .12), g.L / 2 + minf(ww, g.L / 2 - .12), y, y + s.win.y, "win", 5, 0])
			k.wall(g, up, y0, y1, hs if look.windows > 1 else [])
			for z in hs: window(g, z, s, "bay")
			k.box(g, s.trim, 0, g.L, y1 - .2, y1 + .05, 0, .12); k.box(g, s.trim, 0, g.L, y0 - .15, y0, 0, .08)
			k.face(s.roofm, PackedVector3Array([g.pt(0, y1 + .05, .12), g.pt(g.L, y1 + .05, .12), e.pt(t, y1 + .75, 0)]))
			k.face(s.trim, PackedVector3Array([g.pt(g.L, y0 - .15, .08), g.pt(0, y0 - .15, .08), e.pt(t, y0 - .7, 0)]))

func balcony(e: Kit.Edge, c: float, h: float, w: float, o: float, kind: String) -> void:
	var t0 := c - w / 2; var t1 := c + w / 2
	if look.get("far", false):  # one box instead of a slab and three rails
		k.box(e, "railing" if not GF.has(kind) else "frame_dark", t0, t1, h - .2, h + 1.05, 0, o); return
	k.box(e, "concrete", t0, t1, h - .2, h, 0, o)
	var m := "railing" if not GF.has(kind) else "frame_dark"
	k.box(e, m, t0, t1, h + .12, h + 1.05, o - .06, o); k.box(e, m, t0, t0 + .05, h + .12, h + 1.05, 0, o - .06); k.box(e, m, t1 - .05, t1, h + .12, h + 1.05, 0, o - .06)

# ---- on the roof
func extras(E: Array, p: PackedVector2Array, b: Dictionary, s: Dictionary, ea: float, parts: Array, ridge: Dictionary) -> void:
	if s.dormers > 0:
		for e: Kit.Edge in E:
			if e.planes.is_empty() or e.L < 4 or (s.roof == "berlin" and not e.street) or (b.kind == "villas" and not e.street): continue
			var man: bool = s.roof == "mansard"; var n := maxi(1, roundi((e.L - .5) / s.axis))
			if not man: n = maxi(1, n / 2)
			if s.dormers == 1: n = 1
			for i in n: dormer(e, e.L * (i + .5) / n, .35 if man else (.6 if s.roof == "berlin" else 1.2), 1.3 if man or s.dormers > 1 else 1.6, 1.75 if man else 1.5, s, ea, parts)
	if s.get("solar", false):
		var e: Kit.Edge = null
		for x: Kit.Edge in E: if not x.planes.is_empty() and (e == null or x.n.y < e.n.y): e = x
		if e and e.L > 6:
			var m: float = e.planes[0][0]
			for i in int((e.L - 2) / 1.1):
				for j in 2:
					var d0 := .9 + j * 1.45; var t := 1.0 + i * 1.1; var h := ea + .07
					if Kit.roof_h(parts, e.at(t + 1, -d0 - 1.4)) < m * (d0 + 1.3): continue
					k.face("solar", PackedVector3Array([e.pt(t, h + m * d0, -d0), e.pt(t + 1.02, h + m * d0, -d0), e.pt(t + 1.02, h + m * (d0 + 1.38), -d0 - 1.38), e.pt(t, h + m * (d0 + 1.38), -d0 - 1.38)]))
	var dir: Vector2 = ridge.dir; var c := Vector2.ZERO; var best: Kit.Part = parts[0]
	for q in parts: if Kit.area(q.poly) > Kit.area(best.poly): best = q
	for q in best.poly: c += q / best.poly.size()
	for i in s.chimneys + (1 if GF.has(b.kind) and b.k == "front" else 0):
		var q: Vector2 = c + dir * ridge.short * (.3 if i == 0 else -.35) + dir.orthogonal() * (.7 if i == 0 else -1.2)
		if not Geometry2D.is_point_in_polygon(q, p): continue
		var h := ea + Kit.roof_h(parts, q); var g := Kit.Edge.new(q - dir * .35, q + dir * .35); var hh := h + (1.0 if not GF.has(b.kind) else 1.5)
		for o in [[g, .0]]:
			k.box(g, "chimney", 0, .7, h - 1.2, hh, -.45, 0, false); var f := Kit.Edge.new(g.at(.7, -.45), g.at(0, -.45)); k.quad(f, "chimney", 0, .7, h - 1.2, hh); k.box(g, "plinth", -.06, .76, hh, hh + .12, -.51, .06)
	if s.get("turret", false):
		var g := square(c, dir, 1.3); mass(g, ea + Kit.roof_h(parts, c) - 1.0, ea + Kit.roof_h(parts, c) + 2.6, 2.2, "wall_white", "roof_slate", .25)

func dormer(e: Kit.Edge, t: float, d0: float, w: float, h: float, s: Dictionary, ea: float, parts: Array) -> void:
	var y := Kit.roof_h(parts, e.at(t, -d0)); var t0 := t - w / 2; var t1 := t + w / 2
	var want: float = e.planes[0][0] * d0 + e.planes[0][1]
	if absf(y - want) > .1 or absf(Kit.roof_h(parts, e.at(t0 - .3, -d0)) - want) > .1 or absf(Kit.roof_h(parts, e.at(t1 + .3, -d0)) - want) > .1: return
	var top := y + h; var pk := top + .45; var back := d0
	while back < 9 and Kit.roof_h(parts, e.at(t, -back)) < pk: back += .15
	if back >= 9 or Kit.roof_h(parts, e.at(t0, -back)) < top - .3 or Kit.roof_h(parts, e.at(t1, -back)) < top - .3: return
	var b0 := ea + y - .1; var b1 := ea + top; var m: String = "wall_white" if s.roofm != "roof_slate" else s.roofm; if s.wall2 != "" and s.roof != "mansard": m = s.wall2
	k.quad(e, m, t0, t1, b0, b1, -d0)
	k.face(m, PackedVector3Array([e.pt(t0, b0, -back), e.pt(t0, b0, -d0), e.pt(t0, b1, -d0), e.pt(t0, b1, -back)])); k.face(m, PackedVector3Array([e.pt(t1, b0, -d0), e.pt(t1, b0, -back), e.pt(t1, b1, -back), e.pt(t1, b1, -d0)]))
	k.face(m, PackedVector3Array([e.pt(t0, b1, -d0), e.pt(t1, b1, -d0), e.pt(t, ea + pk, -d0)]))
	var o := .15; var oh := .05
	k.face(s.roofm, PackedVector3Array([e.pt(t0 - o, b1 - oh, -d0 + o), e.pt(t, ea + pk + oh, -d0 + o), e.pt(t, ea + pk + oh, -back), e.pt(t0 - o, b1 - oh, -back)]))
	k.face(s.roofm, PackedVector3Array([e.pt(t, ea + pk + oh, -d0 + o), e.pt(t1 + o, b1 - oh, -d0 + o), e.pt(t1 + o, b1 - oh, -back), e.pt(t, ea + pk + oh, -back)]))
	var z := [t - w / 2 + .2, t + w / 2 - .2, b0 + .3, b1 - .12]; var f := Kit.Edge.new(e.at(0, -d0), e.at(e.L, -d0)); window(f, z, s, "gable")

# ---- simple masses for towers and churches
static func square(c: Vector2, d: Vector2, h: float) -> PackedVector2Array:
	var s := d.orthogonal(); var q := PackedVector2Array([c - d * h - s * h, c + d * h - s * h, c + d * h + s * h, c - d * h + s * h])
	if Kit.area(q) < 0: q.reverse()
	return q

func mass(p: PackedVector2Array, h0: float, h1: float, tan_: float, wall: String, roofm: String, over := .25, gables := []) -> Array:
	var E := Kit.edges_of(p)
	for i in E.size():
		E[i].over = over
		if not gables.has(i): E[i].planes = [[tan_, 0.0]]; E[i].mats = [roofm]
	var parts := Kit.make_parts(p, E)
	for e in E:
		k.wall(e, wall, h0, h1)
		if e.planes.is_empty():
			for q in parts: for g in q.gables: if g[0] == e: k.flat(e, wall, Kit.profile(q, e, g[1], g[2]), h1, 0)
	k.roof(parts, h1, .15 if look.detail > 0 else 0.0, "roof_edge")
	return E

func ring(c: Vector2, R: float, n: int, turn := 0.0) -> PackedVector2Array:
	var q := PackedVector2Array()
	for i in n: q.append(c + Vector2.from_angle(turn + TAU * i / n) * R)
	return q

func lathe(c: Vector2, n: int, turn: float, prof: Array, mat: String) -> void:  # [[radius, height] ...] upwards
	for j in prof.size() - 1:
		var a := ring(c, prof[j][0], n, turn); var b := ring(c, prof[j + 1][0], n, turn)
		for i in n:
			var m := (i + 1) % n; var f := PackedVector3Array([Kit.to3(a[i], prof[j][1]), Kit.to3(a[m], prof[j][1]), Kit.to3(b[m], prof[j + 1][1])])
			if prof[j + 1][0] > .01: f.append(Kit.to3(b[i], prof[j + 1][1]))
			if prof[j][0] <= .01: f = PackedVector3Array([f[0], f[2], f[3]])
			k.face(mat, f)

func arch(e: Kit.Edge, c: float, h0: float, w: float, h: float, pointed: bool, trim: String) -> void:
	for x in ([[.18, .03, trim], [0.0, .05, "glass"]] if look.detail > 0 else [[0.0, .03, "glass"]]):
		var g: float = x[0]; var v := w / 2 + g; var y0 := h0 - g; var y1 := h0 + h - w * (.85 if pointed else .5); var q := PackedVector2Array([Vector2(c - v, y0), Vector2(c + v, y0), Vector2(c + v, y1)])
		if pointed: q.append_array([Vector2(c + v * .72, y1 + (w * .85 + g) * .55), Vector2(c, y1 + w * .85 + g * 1.4), Vector2(c - v * .72, y1 + (w * .85 + g) * .55)])
		else: q.append_array([Vector2(c + v * .7, y1 + v * .7), Vector2(c, y1 + v), Vector2(c - v * .7, y1 + v * .7)])
		q.append(Vector2(c - v, y1)); k.flat(e, x[2], q, 0, x[1])
	if look.detail > 0: k.box(e, trim, c - .05, c + .05, h0, h0 + h - w * .3, .05, .09, false)

# kind: village | town | gothic, top: saddle | pyramid | onion | spire. dir points from the tower to the choir.
func church(c: Vector2, dir: Vector2, L: float, W: float, kind: String, top: String) -> void:
	var g := {"village": [6.0, 1.15, 2.9, 14.5, "wall_white", "roof_red", 1.1, 2.6, false], "town": [11.5, 1.3, 4.2, 30.0, "wall_cream", "roof_redbrown", 1.8, 6.5, true], "gothic": [14.0, 1.35, 4.6, 37.0, "wall_brick", "roof_slate", 2.0, 8.0, true]}[kind] as Array
	var up: float = [.75, 1.0, 1.3][look.get("churches", 1)]; var nh: float = g[0]; var tw: float = g[2]; var th: float = maxf(g[3] * up, nh + 4.0); var wall: String = g[4]; var rm: String = g[5]; var pointed: bool = g[8]; var trim := "trim_stone" if kind != "village" else "trim_stone"
	var s := dir.orthogonal(); if dir.cross(s) < 0: s = -s
	var x0 := -L / 2; var choir := minf(W * .75, L * .26); var nave := [x0 + tw * 1.7, L / 2 - choir]
	var rect := func(a: float, b: float, w: float) -> PackedVector2Array: return PackedVector2Array([c + dir * a - s * w, c + dir * b - s * w, c + dir * b + s * w, c + dir * a + s * w])
	var windows := func(E: Array, ids: Array, h0: float, h: float, w: float, gap: float) -> void:
		for i in ids:
			var e: Kit.Edge = E[i]; var n := int(e.L / gap) if look.windows > 0 else 0
			for j in n:
				arch(e, e.L * (j + .5) / n, h0, w, h, pointed, trim)
				if look.detail > 0 and j > 0 and kind != "village": k.box(e, wall, e.L * j / n - .4, e.L * j / n + .4, 0, h0 + h * .8, 0, .9)
	var N: PackedVector2Array = rect.call(nave[0], nave[1], W / 2)
	windows.call(mass(N, -.5, nh, g[1], wall, rm, .35, [1, 3]), [0, 2], nh * .28, g[7] if kind != "village" else 2.6, g[6], 4.2 if kind == "village" else 5.2)
	if kind == "gothic":  # a crossing arm
		var m: float = lerpf(nave[0], nave[1], .74); windows.call(mass(PackedVector2Array([c + dir * (m - 4.5) - s * (W / 2 + 3), c + dir * (m + 4.5) - s * (W / 2 + 3), c + dir * (m + 4.5) + s * (W / 2 + 3), c + dir * (m - 4.5) + s * (W / 2 + 3)]), -.5, nh, g[1] * 1.15, wall, rm, .3, [0, 2]), [0, 2], nh * .28, 9.5, 3.4, 8.0)
	var cw := W * .34; var ce := L / 2; var A := PackedVector2Array([c + dir * (nave[1] - .5) - s * cw, c + dir * (ce - cw * .8) - s * cw, c + dir * ce - s * cw * .42, c + dir * ce + s * cw * .42, c + dir * (ce - cw * .8) + s * cw, c + dir * (nave[1] - .5) + s * cw])
	windows.call(mass(A, -.5, nh * .8, g[1], wall, rm, .3, [5]), [1, 2, 3], nh * .25, nh * .42, minf(1.3, g[6]), 2.4)
	# tower
	var tc := c + dir * (x0 + tw); var T := square(tc, dir, tw); var E := Kit.edges_of(T); var trimm: bool = look.detail > 0
	for e in E: k.wall(e, wall, -.5, th)
	for e: Kit.Edge in E:
		if trimm: for h in [.36, .7, .985]: k.box(e, trim, -.12, e.L + .12, th * h, th * h + .3, 0, .15)
		var two := tw > 3.5; if look.windows == 0: continue
		for x in ([.3, .7] if two else [.5]): arch(e, e.L * x, th * .76, 1.1 if not two else 1.4, th * .16, pointed, trim)
		arch(e, e.L / 2, th * .48, .9 if not two else 1.3, th * .1, pointed, trim)
		if e.n.dot(dir) < -.9:
			var dw := 1.7 if kind == "village" else 2.8; k.quad(e, trim, e.L / 2 - dw / 2 - .3, e.L / 2 + dw / 2 + .3, 0, dw * 1.7 + .3, .04); k.quad(e, "door", e.L / 2 - dw / 2, e.L / 2 + dw / 2, 0, dw * 1.7, .08)
	var turn := dir.angle() + PI / 8; var R := tw * 1.08
	match top:
		"saddle": mass(T, th - .1, th, 1.6, wall, rm, .3, [1, 3] if absf(E[1].u.dot(dir)) < .5 else [0, 2])
		"pyramid": mass(T, th - .1, th, (3.0 if kind == "village" else 3.4) * up, wall, rm if kind == "village" else "roof_slate", .35)
		"onion":
			var m := "roof_copper"; k.surfs.size(); mass(T, th - .1, th, .5, wall, m, .35)
			lathe(tc, 8, turn, [[R * .72, th + tw * .25], [R * .74, th + tw * .75], [R * .98, th + tw * 1.15], [R * .92, th + tw * 1.55], [R * .5, th + tw * 2.0], [R * .3, th + tw * 2.3], [R * .3, th + tw * 2.75], [R * .4, th + tw * 2.95], [R * .3, th + tw * 3.2], [0.0, th + tw * 4.3]], m)
		"spire":
			var H := tw * up * (5.2 if kind == "gothic" else 4.4)
			if kind == "gothic":
				for e: Kit.Edge in E: k.flat(e, wall, PackedVector2Array([Vector2(.3, 0), Vector2(e.L - .3, 0), Vector2(e.L / 2, e.L * .75)]), th, 0); k.face("roof_copper", PackedVector3Array([e.pt(.3, th, 0), e.pt(e.L / 2, th + e.L * .75, 0), Kit.to3(tc, th + e.L * .8)])); k.face("roof_copper", PackedVector3Array([e.pt(e.L / 2, th + e.L * .75, 0), e.pt(e.L - .3, th, 0), Kit.to3(tc, th + e.L * .8)]))
				for q in T: mass(square(q.lerp(tc, .12), dir, .55), th * .9, th + 2.2, 5.0, wall, "roof_copper", .05)
			else: mass(T, th - .1, th, .9, wall, rm, .3)
			lathe(tc, 8, turn, [[R * .98, th], [R * .8, th + tw * .8], [0.0, th + H]], "roof_copper" if kind == "gothic" else "roof_slate")
	var tip := {"saddle": 0.0, "pyramid": tw * up * (3.0 if kind == "village" else 3.4), "onion": tw * 4.3, "spire": tw * up * (5.2 if kind == "gothic" else 4.4)}[top] as float
	if tip > 0 and trimm: var g2 := Kit.Edge.new(tc - s * .05, tc + s * .05); k.box(g2, "gold", 0, .1, th + tip - .3, th + tip + 1.6, -.1, 0); k.box(g2, "gold", -.45, .55, th + tip + .9, th + tip + 1.0, -.1, 0)
