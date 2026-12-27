# PROTOTYPE. Throwaway: which 3D look should the buildings have? See README.md.
extends Node3D
const Kit = preload("res://kit.gd")
const Houses = preload("res://houses.gd")
const Looks = preload("res://looks.gd")
const PLACES := {"old": "Pre-industrial", "gruender": "Gründerzeit", "new": "Contemporary", "churches": "Churches", "village": "Village", "town": "Small town", "borough": "Borough"}
const TOPS := ["pyramid", "saddle", "onion", "spire"]
const NAMES := {"detail": ["Little", "Medium", "Rich"], "windows": ["None", "Flat", "Set back"], "roofs": ["One slope", "With mansards"], "colours": ["Model", "Natural", "Picture book"], "light": ["Soft midday", "Afternoon", "Evening"], "trees": ["No trees", "Trees"], "churches": ["Lower", "Medium", "Higher"], "tops": ["Pyramid", "Saddle", "Onion", "Spire"], "far": ["Full", "Simpler", "All simpler"]}
# ready-made cameras: place, target x, target y, distance, height angle, direction
const SHOTS := {"old": ["old", 6, 6, 98, 17, 12], "gruender": ["gruender", 11, 0, 132, 15, 10], "new": ["new", 5, 0, 136, 18, 12], "churches": ["churches", 5, 0, 330, 9, 0], "village": ["village", 0, 0, 420, 38, 20], "town": ["town", 0, 0, 520, 40, 20], "borough": ["borough", 0, 0, 700, 40, 20]}

const EXTRA := {"trees": 1, "churches": 1, "tops": 0, "far": 0}
var look: Dictionary = Looks.PRESETS.B.duplicate()
var place := "gruender"
var mats := {}
var world: Node3D
var tree_nodes := []
var labels := []
var extra := []
const FAR := 330.0      # metres from which the simpler meshes show
var B := []
var grid := {}
var sun := DirectionalLight3D.new()
var env := Environment.new()
var cam := Camera3D.new()
var at := Vector2.ZERO
var dist := 80.0
var pitch := 24.0
var yaw := 0.0
var ui: Control
var info: Label
var stats := ""

func _ready() -> void:
	look.merge(EXTRA)
	for n in Looks.COLOURS:
		var m := StandardMaterial3D.new(); m.roughness = .95; m.metallic_specular = .2; m.diffuse_mode = BaseMaterial3D.DIFFUSE_LAMBERT
		if n in ["glass", "solar"]: m.roughness = .25; m.metallic_specular = .6
		if n in ["street", "land", "garden", "green", "court", "plaza", "path", "field"]: m.metallic_specular = 0; m.roughness = 1
		mats[n] = m
	add_child(sun); add_child(cam); sun.shadow_enabled = true; sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS; sun.shadow_blur = 1.2
	var we := WorldEnvironment.new(); we.environment = env; add_child(we); cam.near = 1; cam.far = 6000; cam.fov = 35
	env.background_mode = Environment.BG_COLOR; env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR; env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ssao_enabled = true; env.ssao_radius = 2.5; env.ssao_intensity = 1.6
	paint()
	var args := {}
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("="); args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if args.has("shoot"): await shoot(args); get_tree().quit(); return
	make_ui(); go(place); fill_ui()
	if args.has("test"):  # presses every button once, and turns, moves and zooms with the mouse
		await get_tree().process_frame; await get_tree().process_frame
		var names := []
		for row in ui.get_children(): for b in row.get_children(): if b is Button: names.append([row.get_index(), b.get_index()])
		for n in names:
			await get_tree().process_frame
			ui.get_child(n[0]).get_child(n[1]).pressed.emit(); if n[0] == 0: go("village"); fill_ui()
			await get_tree().process_frame; await get_tree().process_frame
		var was := [yaw, at, dist]
		for b in [MOUSE_BUTTON_MASK_LEFT, MOUSE_BUTTON_MASK_RIGHT]: var e := InputEventMouseMotion.new(); e.position = Vector2(700, 300); e.relative = Vector2(40, 10); e.button_mask = b; Input.parse_input_event(e)
		var w := InputEventMouseButton.new(); w.position = Vector2(700, 300); w.button_index = MOUSE_BUTTON_WHEEL_UP; w.pressed = true; Input.parse_input_event(w)
		for i in 3: await get_tree().process_frame
		print("pressed %d buttons; turned %s, moved %s, zoomed %s" % [names.size(), was[0] != yaw, was[1] != at, was[2] != dist]); get_tree().quit(); return
	if args.has("page"):  # a picture of the whole page
		for i in 8: await get_tree().process_frame
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(args.page); get_tree().quit()

func paint() -> void:
	for n in mats: mats[n].albedo_color = Color(Looks.COLOURS[n][look.colours])
	var l: Dictionary = Looks.LIGHTS[look.light]
	sun.rotation_degrees = Vector3(-l.sun[0], -l.sun[1] + 180, 0); sun.light_color = Color(l.sun[2]); sun.light_energy = l.sun[3]
	env.ambient_light_color = Color(l.sky[0]); env.ambient_light_energy = l.sky[1]; env.background_color = Color(l.back)

func place_cam() -> void:
	var p := deg_to_rad(pitch); var y := deg_to_rad(yaw); var t := Vector3(at.x, 30.0 if place == "churches" else 7.0, -at.y)
	cam.position = t + Vector3(sin(y) * cos(p), sin(p), cos(y) * cos(p)) * dist; cam.look_at(t); sun.directional_shadow_max_distance = maxf(120, dist * 2.4)
	cam.near = maxf(.3, dist * .02)

func go(p: String) -> void:
	place = p
	var s: Array = SHOTS.get(p, [p, 0, 0, 300, 35, 20]); at = Vector2(s[1], s[2]); dist = s[3]; pitch = s[4]; yaw = s[5]
	rebuild(); place_cam()

# ---- what stands where
func add(p: Array, kind: String, part: String, l: int, f: Array, phase := 0, x := 0.0, more := {}) -> void:
	var q := PackedVector2Array()
	for v in p: q.append(Vector2(v[0] + x, v[1]))
	var b := {"p": q, "f": f, "k": part, "l": l, "kind": kind, "phase": phase, "main": part == "front"}; b.merge(more); B.append(b)

func rect(x: float, y: float, w: float, d: float) -> Array: return [[x, y], [x + w, y], [x + w, y + d], [x, y + d]]

func singles(p: String) -> void:
	var S := [1, 99, 99, 99]; var N := [99, 99, 99, 99]
	match p:
		"old":
			add(rect(-31, 0, 10.5, 7.3), "village", "front", 1, S, 0, 0, {"seed": 11, "set": {"timber": false, "wall": "wall_white"}})
			add(rect(-15, 0, 8.5, 16), "village", "front", 2, S, 0, 0, {"seed": 5, "set": {"timber": true, "wall": "wall_cream", "wall2": "wall_white", "roofm": "roof_red"}}); add(rect(-15, 24, 20, 10), "village", "rear", 1, S, 0, 0, {"seed": 3}); add(rect(-1.5, 3, 6.5, 15), "village", "wing", 1, [99, 99, 99, 9], 0, 0, {"seed": 4, "set": {"wall": "stone"}})
			add(rect(12, 0, 7.8, 11.5), "town", "front", 3, S, 0, 0, {"seed": 8, "set": {"timber": true, "wall2": "wall_cream", "wall": "stone"}}); add(rect(20.7, 0, 7.4, 11), "town", "front", 2, S, 0, 0, {"seed": 21, "set": {"timber": false, "wall": "wall_rose"}}); add(rect(28.1, 0, 14, 10.5), "town", "front", 2, S, 0, 0, {"seed": 14, "set": {"timber": true, "wall2": "wall_ochre", "wall": "wall_cream", "roofm": "roof_redbrown"}})
		"gruender":
			add([[-45, 0], [-24, 0], [-24, 12.5], [-32.5, 12.5], [-32.5, 21], [-45, 21]], "tenements", "front", 5, [1, 99, 99, 99, 99, 1], 1, 0, {"seed": 2, "set": {"wall": "stone", "wall2": "wall_sand", "bay": true}})
			add(rect(-24, 0, 18, 12.5), "tenements", "front", 5, S, 1, 0, {"seed": 7, "set": {"wall": "stone", "wall2": "wall_ochre", "roof": "berlin", "bay": false}}); add(rect(-11.5, 12.5, 5.5, 14), "tenements", "wing", 4, N, 1, 0, {"seed": 4}); add(rect(-6, 0, 17, 12.5), "tenements", "front", 4, S, 1, 0, {"seed": 13, "set": {"wall": "trim_stone", "wall2": "wall_brick", "roof": "mansard", "bay": false}})
			for i in 3: add(rect(17 + i * 8, 0, 8, 12.5), "rows", "front", 3, S, 1, 0, {"seed": 30 + i, "set": [{"wall": "wall_brick", "roof": "mansard", "bay": false}, {"wall": "wall_cream", "roof": "ridge", "bay": true}, {"wall": "wall_blue", "roof": "mansard", "bay": false}][i]})
			add(rect(50, 0, 15, 13), "villas", "front", 2, S, 1, 0, {"seed": 41, "set": {"wall": "wall_cream", "roof": "hip"}})
		"new":
			add(rect(-52, 0, 24, 14), "apartments", "front", 5, S, 2, 0, {"seed": 3, "set": {"wall": "wall_white", "setback": true, "roofm": "roof_green"}})
			add(rect(-20, 0, 19, 14), "inner_city", "front", 6, S, 2, 0, {"seed": 6, "set": {"wall": "wall_brick", "setback": false}}); add(rect(-1, 0, 17, 14), "inner_city", "front", 5, S, 2, 0, {"seed": 9, "set": {"wall": "wall_white", "setback": true}})
			add(rect(26, 0, 11, 9.5), "village_edge", "front", 2, S, 2, 0, {"seed": 5, "set": {"wall": "wall_white", "roofm": "roof_anthracite", "solar": true}}); add(rect(37, 2, 3.2, 6), "village_edge", "garage", 1, S, 2, 0, {"seed": 5}); add(rect(48, 0, 12.5, 10), "village_edge", "front", 1, S, 2, 0, {"seed": 12, "set": {"wall": "wall_cream", "roofm": "roof_red"}})
		"churches":
			var c := [[-88, 23, 12, "village", "saddle"], [-60, 23, 12, "village", "pyramid"], [-32, 27, 12, "village", "onion"], [4, 45, 20, "town", "pyramid"], [46, 45, 20, "town", "spire"], [96, 50, 26, "gothic", "spire"]]
			for x in c: B.append({"church": x, "p": PackedVector2Array()})

func load_layout(p: String) -> Dictionary:
	var d: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://data/%s.json" % p))
	for b in d.buildings:
		var q := PackedVector2Array()
		for v in b.p: q.append(Vector2(v[0], v[1]))
		b.p = q; b.l = int(b.l); b.phase = int(b.phase)
		if b.k == "public" and (b.church or q.size() > 8 and b.phase == 0):  # churches get a model that fits their outline
			var best := 1e9; var dir := Vector2.RIGHT; var c := Vector2.ZERO; var L := 0.0; var W := 0.0
			for e in Kit.edges_of(q):
				var x := [1e9, -1e9, 1e9, -1e9]
				for v in q: x = [minf(x[0], v.dot(e.u)), maxf(x[1], v.dot(e.u)), minf(x[2], v.dot(e.n)), maxf(x[3], v.dot(e.n))]
				if (x[1] - x[0]) * (x[3] - x[2]) < best and e.L > 3:
					best = (x[1] - x[0]) * (x[3] - x[2]); c = e.u * (x[0] + x[1]) / 2 + e.n * (x[2] + x[3]) / 2; dir = e.u if x[1] - x[0] > x[3] - x[2] else e.n; L = maxf(x[1] - x[0], x[3] - x[2]); W = minf(x[1] - x[0], x[3] - x[2])
			if dir.x < 0: dir = -dir
			b.church = ["", L, W, "gothic" if b.phase == 1 else ("village" if L < 35 else "town"), "spire" if b.phase == 1 else TOPS[look.tops]]; b.c = c; b.dir = dir
		else: b.erase("church")
	B = d.buildings
	return d

func covered(q: Vector2, me: int) -> float:
	var r := 0.0
	for i in grid.get(Vector2i(floori(q.x / 16), floori(q.y / 16)), []):
		if i != me and B[i].h > r and Geometry2D.is_point_in_polygon(q, B[i].p): r = B[i].h
	return r

func rebuild() -> void:
	var t := Time.get_ticks_msec()
	if world: world.queue_free()
	world = Node3D.new(); world.name = "settlement"; add_child(world); B = []; grid = {}; tree_nodes = []; labels = []
	var d := {}; var layout := place in ["village", "town", "borough"]
	if layout: d = load_layout(place)
	else: singles(place)
	for i in B.size():
		var b: Dictionary = B[i]
		if b.has("church"): b.h = 12.0; b.s = {}
		else:
			var h := Houses.new(); h.look = look; h.r.seed = hash([place, b.get("seed", i), 7]); b.s = h.style(b)
			for z in b.get("set", {}): if z != "roof" or look.roofs > 0: b.s[z] = b.set[z]
			b.h = h.height(b, b.s)
		if b.p.is_empty(): continue
		var r := Rect2(b.p[0], Vector2.ZERO)
		for q in b.p: r = r.expand(q)
		for x in range(floori(r.position.x / 16), floori(r.end.x / 16) + 1): for y in range(floori(r.position.y / 16), floori(r.end.y / 16) + 1):
			grid.get_or_add(Vector2i(x, y), []).append(i)
	var cells := {}  # buildings that stand together share one mesh
	for i in B.size(): cells.get_or_add(Vector2i((B[i].p[0] / 90).floor()) if layout else Vector2i.ZERO, []).append(i)
	var two: bool = look.far == 1 and layout; var C := cells.values(); var n := C.size() * (2 if two else 1); var kits := []; kits.resize(n)
	var id := WorkerThreadPool.add_group_task(func(g): kits[g] = make(C[g % C.size()], g >= C.size()), n)
	WorkerThreadPool.wait_for_group_task_completion(id)
	var tri := 0; var far := 0; var bytes := 0
	for g in n:
		var k: Kit = kits[g]; var m := MeshInstance3D.new(); m.mesh = k.mesh(mats); world.add_child(m)
		if g >= C.size(): m.visibility_range_begin = FAR; far += k.triangles(); continue
		tri += k.triangles(); if two: m.visibility_range_end = FAR
		for z in k.surfs: bytes += k.surfs[z].v.size() * 24 + k.surfs[z].i.size() * (2 if k.surfs[z].v.size() < 65536 else 4)
	ground(d); trees(d)
	stats = "%d buildings, %d k triangles%s, %.1f MB, %.1f s" % [B.size(), tri / 1000, " (%d k far away)" % (far / 1000) if two else "", bytes / 1e6, (Time.get_ticks_msec() - t) / 1000.0]; print(place, " ", look, " ", stats)

func make(ids: Array, far: bool) -> Kit:
	var h := Houses.new(); h.k = Kit.new(); h.look = look.duplicate(); h.look.far = far or look.far == 2; h.cover = covered
	for i in ids:
		var b: Dictionary = B[i]; h.r.seed = hash([place, b.get("seed", i), 9])
		if b.has("church"):
			var c: Array = b.church
			h.church(b.get("c", Vector2(c[0] if c[0] is int else 0, 0)), b.get("dir", Vector2(.5, .86).normalized()), c[1], c[2], c[3], c[4])
		else: h.build(b, b.s, i)
	return h.k

func ground(d: Dictionary) -> void:
	var k := Kit.new(); var R := 3000.0
	k.level("field" if not d.is_empty() else "land", PackedVector2Array([Vector2(-R, -R), Vector2(R, -R), Vector2(R, R), Vector2(-R, R)]), -.45)
	if d.is_empty(): k.level("street", PackedVector2Array([Vector2(-R, -14), Vector2(R, -14), Vector2(R, -1.2 if place != "churches" else -14.1), Vector2(-R, -1.2 if place != "churches" else -14.1)]), -.05); k.level("court", PackedVector2Array([Vector2(-R, -1.2), Vector2(R, -1.2), Vector2(R, 0), Vector2(-R, 0)]), -.02)
	else:
		var i := 0
		for g in d.ground:
			i += 1
			for p in g.p:
				var q := PackedVector2Array()
				for v in p: q.append(Vector2(v[0], v[1]))
				k.level(g.m, q, -.42 + i * .4 / d.ground.size())
		for w in d.walls:
			for j in w.size() - 1:
				var a := Vector2(w[j][0], w[j][1]); var b := Vector2(w[j + 1][0], w[j + 1][1])
				if a.distance_to(b) > .1: var e := Kit.Edge.new(a, b); k.box(e, "stone", 0, e.L, -.4, 1.7, -.35, 0); var f := Kit.Edge.new(b, a); k.quad(f, "stone", 0, f.L, -.4, 1.7, .35)
	var m := MeshInstance3D.new(); m.mesh = k.mesh(mats); world.add_child(m)

func trees(d: Dictionary) -> void:
	if look.trees == 0: return
	var T: Array = d.get("trees", [])
	if d.is_empty() and place != "churches": T = {"old": [[-36, 6, 2.4], [-20, 14, 2.6], [9, 12, 2.3], [-3, 38, 3], [46, 8, 2.8]], "gruender": [[-40, -4, 2.3], [-28, -4, 2.3], [-16, -4, 2.3], [-4, -4, 2.3], [8, -4, 2.3], [45, 5, 3], [70, 4, 3.4], [68, 14, 3]], "new": [[-24, 5, 2.2], [-46, 19, 2.8], [-12, 20, 2.8], [21, 6, 2.5], [44, 13, 2.2], [66, 7, 2.6]]}[place]
	var r := RandomNumberGenerator.new(); r.seed = 4
	for kind in 2:
		var k := Kit.new(); var h := Houses.new(); h.k = k; var c := "tree_a" if kind == 0 else "tree_b"
		h.lathe(Vector2.ZERO, 6, 0, [[.13, -.5], [.09, .9]], "trunk")
		var pr := [[0.0, .62], [.6, .8], [.98, 1.35], [.9, 2.0], [.5, 2.5], [0.0, 2.72]] if kind == 0 else [[0.0, .55], [.7, .75], [1.0, 1.2], [.75, 1.75], [0.0, 2.15]]
		for j in pr.size() - 1: h.lathe(Vector2.ZERO, 7, j * .4, [pr[j], pr[j + 1]], c) if false else h.lathe(Vector2.ZERO, 8, 0, [pr[j], pr[j + 1]], c)
		var mm := MultiMesh.new(); mm.transform_format = MultiMesh.TRANSFORM_3D; mm.mesh = k.mesh(mats); var X := []
		for i in T.size():
			if i % 3 == 0 != (kind == 1): continue
			var q := Vector2(T[i][0], T[i][1])
			if covered(q, -1) > 0: continue
			var s: float = T[i][2] * r.randf_range(.8, 1.15); X.append(Transform3D(Basis.from_euler(Vector3(0, r.randf() * TAU, 0)).scaled(Vector3(s, s * r.randf_range(.9, 1.2), s)), Vector3(q.x, 0, -q.y)))
		mm.instance_count = X.size()
		for i in X.size(): mm.set_instance_transform(i, X[i])
		var n := MultiMeshInstance3D.new(); n.multimesh = mm; world.add_child(n)

# ---- screenshots: godot --path . -- --shoot=out --shots=old,town:x:y:dist:pitch:yaw --looks=A,B,C
func shoot(args: Dictionary) -> void:
	DirAccess.make_dir_recursive_absolute(args.shoot); var last := ""
	for l in args.get("looks", "A,B,C").split(","):
		look = Looks.PRESETS[l[0]].duplicate(); look.merge(EXTRA); var tag: String = l
		for z in l.split("+").slice(1): var kv: PackedStringArray = z.split(":"); look[kv[0]] = int(kv[1])
		tag = tag.replace(":", "").replace("+", "_"); paint()
		if args.has("fps"): await speed(args.fps); continue
		for s in args.get("shots", "old,gruender,new,churches").split(","):
			var v: PackedStringArray = s.split(":")
			if v[0] + str(look) != last: place = v[0]; go(place); last = v[0] + str(look)
			if v.size() > 5: at = Vector2(float(v[1]), float(v[2])); dist = float(v[3]); pitch = float(v[4]); yaw = float(v[5]); place_cam()
			for i in 6: await get_tree().process_frame
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png("%s/%s_%s%s.png" % [args.shoot, v[0], (v[6] + "_") if v.size() > 6 else "", tag])

func speed(p: String) -> void:  # frames per second with five copies next to each other, and the size of a real GLB file
	go(p); var doc := GLTFDocument.new(); var st := GLTFState.new(); var only := Node3D.new()
	for m in world.get_children(): if m is MeshInstance3D and m.visibility_range_begin == 0: only.add_child(m.duplicate())
	if p == "village": doc.append_from_scene(only, st); print("  GLB without trees, by Godot: %.1f MB" % (doc.generate_buffer(st).size() / 1e6))
	var trees_ := Node3D.new(); var joined := 0; var count := 0
	for m in world.get_children(): if m is MultiMeshInstance3D:
		count += m.multimesh.instance_count
		for i in m.multimesh.instance_count: var x := MeshInstance3D.new(); x.mesh = m.multimesh.mesh; x.transform = m.multimesh.get_instance_transform(i); trees_.add_child(x)
		for j in m.multimesh.mesh.get_surface_count(): joined += m.multimesh.instance_count * (m.multimesh.mesh.surface_get_array_len(j) * 24 + m.multimesh.mesh.surface_get_array_index_len(j) * 2)
	st = GLTFState.new(); doc = GLTFDocument.new(); doc.append_from_scene(trees_, st); print("  %d trees: %.2f MB sharing two models, %.1f MB joined" % [count, doc.generate_buffer(st).size() / 1e6, joined / 1e6])
	for i in [1, 2, 3, 4]: var w: Node3D = world.duplicate(); add_child(w); w.position = Vector3([0, 1500, 1500, 0, -1500][i], 0, [0, 0, -1500, -1500, 0][i]); extra.append(w)
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	for v in [["all", 0, 0, 2600, 42, 20], ["one Borough", 0, 0, 1000, 42, 20], ["street", -190, -190, 200, 30, 35]]:
		at = Vector2(v[1], v[2]); dist = v[3]; pitch = v[4]; yaw = v[5]; place_cam()
		for i in 30: await get_tree().process_frame
		var t := Time.get_ticks_usec()
		for i in 150: await get_tree().process_frame
		print("  %s: %d frames per second, %d k triangles drawn" % [v[0], 150e6 / (Time.get_ticks_usec() - t), RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME) / 1000])
	for w in extra: w.queue_free()
	extra = []

# ---- the page around it
func make_ui() -> void:
	var c := CanvasLayer.new(); add_child(c); var p := PanelContainer.new(); c.add_child(p); p.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE); p.grow_vertical = Control.GROW_DIRECTION_BEGIN
	ui = VBoxContainer.new(); p.add_child(ui); fill_ui()

func fill_ui() -> void:
	for x in ui.get_children(): x.queue_free()
	var row := func(title: String) -> HFlowContainer:
		var h := HFlowContainer.new(); var t := Label.new(); t.text = title; h.add_child(t); ui.add_child(h); return h
	var but := func(h: HFlowContainer, text: String, on: bool, f: Callable) -> void:
		var b := Button.new(); b.text = text; b.toggle_mode = true; b.button_pressed = on; b.focus_mode = Control.FOCUS_NONE; b.pressed.connect(f); h.add_child(b)
	var a: HFlowContainer = row.call("Show ")
	for p in PLACES: but.call(a, PLACES[p], p == place, func(): go(p); fill_ui())
	var h: HFlowContainer = row.call("Direction ")
	for l in Looks.PRESETS:
		var on := true
		for z in Looks.PRESETS[l]: if look[z] != Looks.PRESETS[l][z]: on = false
		but.call(h, "  %s  " % l, on, func(): look.merge(Looks.PRESETS[l], true); paint(); rebuild(); fill_ui())
	for z in NAMES:
		if z == "light": h = row.call("")
		var t := Label.new(); t.text = "   " + {"tops": "Old church tops", "churches": "Church height", "far": "Far away"}.get(z, z.capitalize()) + " "; h.add_child(t)
		for i in NAMES[z].size(): but.call(h, NAMES[z][i], look[z] == i, func():
			look[z] = i; paint()
			if z not in ["colours", "light"]: rebuild()
			fill_ui())
	info = Label.new(); info.text = stats + ".  Drag: turn.  Right drag: move.  Wheel: zoom."; ui.add_child(info)

func _unhandled_input(e: InputEvent) -> void:
	if e is InputEventMouseMotion:
		if e.button_mask & MOUSE_BUTTON_MASK_LEFT: yaw -= e.relative.x * .3; pitch = clampf(pitch + e.relative.y * .25, 3, 89); place_cam()
		elif e.button_mask & (MOUSE_BUTTON_MASK_RIGHT | MOUSE_BUTTON_MASK_MIDDLE):
			var y := deg_to_rad(yaw); var m := dist * .0009; at += (Vector2(-cos(y), sin(y)) * e.relative.x + Vector2(sin(y), cos(y)) * e.relative.y) * m; place_cam()
	elif e is InputEventMouseButton and e.pressed:
		if e.button_index == MOUSE_BUTTON_WHEEL_UP: dist = maxf(12, dist * .88); place_cam()
		elif e.button_index == MOUSE_BUTTON_WHEEL_DOWN: dist = minf(2500, dist * 1.13); place_cam()
