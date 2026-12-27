# PROTOTYPE. Throwaway geometry: walls with windows, and roofs as the lowest of several sloping planes.
# Layout coordinates are Vector2 (x east, y north) in metres; outlines run anticlockwise.
extends RefCounted

class Surf:
	var v := PackedVector3Array()
	var n := PackedVector3Array()
	var i := PackedInt32Array()

var surfs := {}

func face(mat: String, p: PackedVector3Array) -> void:  # convex, anticlockwise seen from outside
	if p.size() < 3: return
	var s: Surf = surfs.get(mat)
	if s == null:
		s = Surf.new(); surfs[mat] = s
	var nor := Vector3.ZERO
	for k in range(1, p.size() - 1): nor += (p[k] - p[0]).cross(p[k + 1] - p[0])
	if nor.length_squared() < 1e-9: return
	nor = nor.normalized()
	var o := s.v.size()
	for q in p:
		s.v.append(q); s.n.append(nor)
	for k in range(1, p.size() - 1):
		s.i.append(o); s.i.append(o + k + 1); s.i.append(o + k)

static func to3(q: Vector2, h: float) -> Vector3: return Vector3(q.x, h, -q.y)

static func clip(p: PackedVector2Array, a: float, b: float, c: float) -> PackedVector2Array:  # keeps a x + b y + c >= 0
	var r := PackedVector2Array()
	var m := p.size()
	for k in m:
		var q := p[k]; var w := p[(k + 1) % m]
		var dq := a * q.x + b * q.y + c; var dw := a * w.x + b * w.y + c
		if dq >= 0: r.append(q)
		if (dq > 0 and dw < 0) or (dq < 0 and dw > 0): r.append(q.lerp(w, dq / (dq - dw)))
	return r

static func area(p: PackedVector2Array) -> float:
	var t := 0.0
	for k in p.size(): t += p[k].cross(p[(k + 1) % p.size()])
	return t / 2

# ---- one edge of an outline: t runs along it, h up, o outwards
class Edge:
	var a: Vector2
	var b: Vector2
	var u: Vector2
	var n: Vector2
	var L: float
	var planes := []      # [tan, height above the eaves at the wall]; empty = vertical gable
	var mats := []        # one roof material per plane
	var over := 0.0
	var party := false
	var street := false
	func _init(p: Vector2, q: Vector2) -> void:
		a = p; b = q; L = p.distance_to(q); u = (q - p) / L; n = Vector2(u.y, -u.x)
	func pt(t: float, h: float, o := 0.0) -> Vector3:
		var q := a + u * t + n * o
		return Vector3(q.x, h, -q.y)
	func at(t: float, o := 0.0) -> Vector2: return a + u * t + n * o
	func plane(k: int) -> Vector3:
		var m: float = planes[k][0]
		return Vector3(-n.x * m, -n.y * m, planes[k][1] + m * a.dot(n))

static func edges_of(p: PackedVector2Array) -> Array:
	var r := []
	for k in p.size(): r.append(Edge.new(p[k], p[(k + 1) % p.size()]))
	return r

func quad(e: Edge, mat: String, t0: float, t1: float, h0: float, h1: float, o := 0.0) -> void:
	if t1 - t0 < 0.005 or h1 - h0 < 0.005: return
	face(mat, PackedVector3Array([e.pt(t0, h0, o), e.pt(t1, h0, o), e.pt(t1, h1, o), e.pt(t0, h1, o)]))

func box(e: Edge, mat: String, t0: float, t1: float, h0: float, h1: float, o0: float, o1: float, bottom := true) -> void:
	face(mat, PackedVector3Array([e.pt(t0, h0, o1), e.pt(t1, h0, o1), e.pt(t1, h1, o1), e.pt(t0, h1, o1)]))
	face(mat, PackedVector3Array([e.pt(t0, h1, o1), e.pt(t1, h1, o1), e.pt(t1, h1, o0), e.pt(t0, h1, o0)]))
	face(mat, PackedVector3Array([e.pt(t0, h0, o0), e.pt(t0, h0, o1), e.pt(t0, h1, o1), e.pt(t0, h1, o0)]))
	face(mat, PackedVector3Array([e.pt(t1, h0, o1), e.pt(t1, h0, o0), e.pt(t1, h1, o0), e.pt(t1, h1, o1)]))
	if bottom: face(mat, PackedVector3Array([e.pt(t0, h0, o0), e.pt(t1, h0, o0), e.pt(t1, h0, o1), e.pt(t0, h0, o1)]))

func wall(e: Edge, mat: String, h0: float, h1: float, holes := []) -> void:  # holes: [t0, t1, h0, h1, ...], never overlapping
	if h1 - h0 < 0.01: return
	var cuts := [h0, h1]; var mine := []
	for q in holes:
		if q[2] < h1 - 0.01 and q[3] > h0 + 0.01:
			mine.append(q); cuts.append(clampf(q[2], h0, h1)); cuts.append(clampf(q[3], h0, h1))
	if mine.is_empty():
		quad(e, mat, 0, e.L, h0, h1); return
	cuts.sort(); mine.sort_custom(func(x, y): return x[0] < y[0])
	for k in cuts.size() - 1:
		var c0: float = cuts[k]; var c1: float = cuts[k + 1]
		if c1 - c0 < 0.01: continue
		var t := 0.0
		for q in mine:
			if q[2] <= c0 + 0.005 and q[3] >= c1 - 0.005:
				quad(e, mat, t, q[0], c0, c1); t = q[1]
		quad(e, mat, t, e.L, c0, c1)

# ---- roofs. A roof is the lowest of its planes on a convex outline. Other outlines are cut at their inward corners
# into convex parts that overlap, and the highest part shows.
class Part:
	var poly: PackedVector2Array
	var planes := []   # Vector3: height = x * px + y * py + z, above the eaves
	var mats := []
	var gables := []   # [Edge, t0, t1]
	var big: PackedVector2Array

static func split(p: PackedVector2Array, depth := 0) -> Array:
	var m := p.size()
	if depth < 6:
		for k in m:
			var a := p[(k + m - 1) % m]; var q := p[k]; var b := p[(k + 1) % m]
			var d1 := (q - a).normalized(); var d2 := (b - q).normalized()
			if d1.cross(d2) < -0.06:
				var r := []
				for d: Vector2 in [d1, d2]:
					var s := Vector2(-d.y, d.x) * 400; var z := d * 400
					for x in Geometry2D.intersect_polygons(p, PackedVector2Array([q - z, q + z, q + z + s, q - z + s])):
						if area(x) < 0: x.reverse()
						if area(x) > 1.0: r.append_array(split(x, depth + 1))
				return r
	return [p]

static func make_parts(p: PackedVector2Array, edges: Array) -> Array:
	var out := []
	for q in split(p):
		var part := Part.new(); part.poly = q
		var big := PackedVector2Array([Vector2(-9e3, -9e3), Vector2(9e3, -9e3), Vector2(9e3, 9e3), Vector2(-9e3, 9e3)])
		for k in q.size():
			var a: Vector2 = q[k]; var b: Vector2 = q[(k + 1) % q.size()]
			if a.distance_to(b) < 0.05: continue
			var best: Edge = null; var bd := 0.3
			for e: Edge in edges:
				var d := absf((a - e.a).dot(e.n)) + absf((b - e.a).dot(e.n))
				if d < bd and (b - a).dot(e.u) > 0: bd = d; best = e
			if best == null:
				var m := (b - a).normalized().orthogonal() * -1.0
				if m.dot(q[(k + 2) % q.size()] - a) < 0: m = -m
				big = clip(big, m.x, m.y, -m.dot(a)); continue
			var t0 := (a - best.a).dot(best.u); var t1 := (b - best.a).dot(best.u)
			var real := t0 > -0.1 and t1 < best.L + 0.1
			big = clip(big, -best.n.x, -best.n.y, best.n.dot(best.a) + (best.over if real else 0.0))
			if best.planes.is_empty(): part.gables.append([best, maxf(t0, 0), minf(t1, best.L)])
			for z in best.planes.size(): part.planes.append(best.plane(z)); part.mats.append(best.mats[z])
		part.big = big
		out.append(part)
	return out

static func roof_h(parts: Array, q: Vector2) -> float:
	var r := 0.0
	for p: Part in parts:
		if Geometry2D.is_point_in_polygon(q, p.poly):
			var h := 99.0
			for z: Vector3 in p.planes: h = minf(h, z.x * q.x + z.y * q.y + z.z)
			r = maxf(r, h)
	return r

func roof(parts: Array, eaves: float, thick: float, edge_mat: String) -> void:
	for p: Part in parts:
		for k in p.planes.size():
			var z: Vector3 = p.planes[k]; var f := p.big
			for j in p.planes.size():
				if j == k: continue
				var w: Vector3 = p.planes[j] - z
				f = clip(f, w.x, w.y, w.z + (1e-5 if j > k else 0.0))
				if f.size() < 3: break
			if f.size() < 3 or area(f) < 0.02: continue
			var up := PackedVector3Array(); var down := PackedVector3Array()
			for q in f: up.append(to3(q, eaves + z.x * q.x + z.y * q.y + z.z))
			face(p.mats[k], up)
			if thick <= 0: continue
			for q in up: down.append(q - Vector3(0, thick, 0))
			for q in f.size():
				var a := f[q]; var b := f[(q + 1) % f.size()]; var rim := false
				for g in p.big.size():
					var c := p.big[g]; var d := (p.big[(g + 1) % p.big.size()] - c).normalized()
					if absf((a - c).cross(d)) < 0.01 and absf((b - c).cross(d)) < 0.01: rim = true
				if rim:
					var w := (q + 1) % f.size()
					face(edge_mat, PackedVector3Array([down[q], down[w], up[w], up[q]]))
			down.reverse(); face(edge_mat, down)

static func profile(p: Part, e: Edge, t0: float, t1: float) -> PackedVector2Array:  # the gable wall above the eaves, as (t, h)
	var r := PackedVector2Array([Vector2(t0, 0), Vector2(t1, 0), Vector2(t1, 60), Vector2(t0, 60)])
	for z: Vector3 in p.planes:
		var h0 := z.x * e.a.x + z.y * e.a.y + z.z; var m := z.x * e.u.x + z.y * e.u.y
		r = clip(r, m, -1, h0)
	return r

func flat(e: Edge, mat: String, p: PackedVector2Array, h: float, o: float) -> void:
	var q := PackedVector3Array()
	for x in p: q.append(e.pt(x.x, h + x.y, o))
	face(mat, q)

func level(mat: String, p: PackedVector2Array, h: float) -> void:  # any flat outline
	var ix := Geometry2D.triangulate_polygon(p)
	for k in range(0, ix.size(), 3):
		var t := PackedVector2Array([p[ix[k]], p[ix[k + 1]], p[ix[k + 2]]])
		if area(t) < 0: t.reverse()
		face(mat, PackedVector3Array([to3(t[0], h), to3(t[1], h), to3(t[2], h)]))

func beam(e: Edge, mat: String, a: Vector2, b: Vector2, w: float, h: float, o: float, inside := PackedVector2Array()) -> void:
	var d := (b - a).normalized(); var s := Vector2(-d.y, d.x) * w / 2
	var p := PackedVector2Array([a - s, b - s, b + s, a + s])
	for k in inside.size():
		var q := inside[k]; var z := inside[(k + 1) % inside.size()] - q
		p = clip(p, -z.y, z.x, z.y * q.x - z.x * q.y)
		if p.size() < 3: return
	flat(e, mat, p, h, o)

func mesh(mats: Dictionary) -> ArrayMesh:
	var m := ArrayMesh.new()
	for k in surfs:
		var s: Surf = surfs[k]; var a := []; a.resize(Mesh.ARRAY_MAX)
		a[Mesh.ARRAY_VERTEX] = s.v; a[Mesh.ARRAY_NORMAL] = s.n; a[Mesh.ARRAY_INDEX] = s.i
		m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a)
		if not mats.has(k): push_error("no material " + k)
		m.surface_set_material(m.get_surface_count() - 1, mats.get(k))
	return m

func triangles() -> int:
	var t := 0
	for k in surfs: t += surfs[k].i.size() / 3
	return t
