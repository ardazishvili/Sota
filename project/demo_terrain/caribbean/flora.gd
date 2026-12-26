@tool
extends RefCounted

const BARK := Color("80593b")
const SHADE := Color("135841")
const SUN := Color("9fcf36")

var _rng := RandomNumberGenerator.new()
var _tool := SurfaceTool.new()


static func build(kind: String, variant: int) -> ArrayMesh:
	var plant := new()
	plant._rng.seed = 419 + variant * 151
	plant._tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	plant._tool.set_smooth_group(-1)
	match kind:
		"Tree", "Mangrove":
			plant._tree(kind == "Mangrove")
		"Shrub":
			plant._shrub(variant % 2 == 1)
		"Banana":
			plant._banana()
		"Grass":
			plant._grass()
		"Frond":
			plant._frond()
		_:
			push_error("Unknown Caribbean plant " + kind)
			return ArrayMesh.new()

	var material := StandardMaterial3D.new()
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.roughness = 0.94
	# A little bounced light keeps dense, self-shadowed foliage readable.
	material.emission_enabled = true
	material.emission = Color("565422") if kind == "Grass" else Color(0.012, 0.026, 0.009)
	plant._tool.set_material(material)
	plant._tool.index()
	return plant._tool.commit()


func _tree(mangrove: bool) -> void:
	var size := 0.47 if mangrove else 1.0
	var fork := _radial(_rng.randf() * TAU) * 0.025 + Vector3.UP * 0.19
	_branch(Vector3.ZERO, fork * size, 0.035 * size, 0.021 * size)
	for i in 7:
		var direction := _radial(i * TAU / 7.0 + _rng.randf_range(-0.2, 0.2))
		var foot := direction * _rng.randf_range(0.06, 0.11) * size
		var knee := foot * 0.78 + Vector3.UP * (0.066 if mangrove else 0.032)
		var start := fork * size if mangrove else Vector3.UP * 0.065
		_branch(start, knee, 0.011, 0.008)
		_branch(knee, foot, 0.009, 0.005)

	var tint := _rng.randf_range(-0.24, 0.30)
	var count := _rng.randi_range(5, 7)
	for i in count:
		var direction := _radial(i * TAU / count + _rng.randf_range(-0.3, 0.3))
		var center := direction * _rng.randf_range(0.09, 0.13)
		center.y = _rng.randf_range(0.28, 0.36)
		var elbow := fork.lerp(center, 0.57) - Vector3.UP * 0.028
		_branch(fork * size, elbow * size, 0.017 * size, 0.012 * size)
		_branch(elbow * size, center * size, 0.013 * size, 0.006 * size)
		_crown(center * size, _rng.randf_range(0.081, 0.104) * size, tint)
	var top := (fork + Vector3.UP * 0.20) * size
	_branch(fork * size, top, 0.021 * size, 0.009 * size)
	_crown(top, 0.118 * size, tint + 0.09)


func _shrub(flowering: bool) -> void:
	var hue := _rng.randf_range(0.0, 0.19)
	for i in 5:
		var center := _radial(i * TAU / 5.0) * _rng.randf_range(0.032, 0.067)
		center.y = _rng.randf_range(0.04, 0.075)
		_branch(Vector3.ZERO, center, 0.009, 0.004)
		var radius := _rng.randf_range(0.045, 0.065)
		_crown(center, radius, hue)
		if flowering:
			_flower(center + Vector3.UP * radius * 0.89)
	_crown(Vector3.UP * 0.074, 0.057, hue)


func _flower(center: Vector3) -> void:
	var petals := Color("ff6755").lerp(Color("ffb64b"), _rng.randf())
	for i in 5:
		var direction := _radial(i * TAU / 5.0)
		var side := direction.cross(Vector3.UP) * 0.006
		var edge := center + direction * 0.008 + Vector3.UP * 0.005
		_triangle(center, edge - side, edge + side, Vector3.UP, petals)
		_triangle(edge - side, edge + side, edge + direction * 0.006, Vector3.UP, petals)
	_triangle(center + Vector3(0.005, 0.004, 0), center + Vector3(-0.003, 0.004, 0.004),
			center + Vector3(-0.003, 0.004, -0.004), Vector3.UP, Color("fff3a0"))


# Uneven lobes fill the canopy. Folded leaves rooted in the outer ring break up its outline.
func _crown(center: Vector3, radius: float, tint: float) -> void:
	var ring := PackedVector3Array()
	var phase := _rng.randf() * TAU
	for i in 9:
		var direction := _radial(phase + i * TAU / 9.0)
		var point := center + direction * radius * _rng.randf_range(0.8, 1.09)
		point.y += radius * _rng.randf_range(-0.28, 0.24)
		ring.append(point)
	var upper := center + Vector3.UP * radius * 0.89
	var lower := center - Vector3.UP * radius * 0.78
	for i in ring.size():
		var a := ring[i - 1]
		var b := ring[i]
		var normal := (a + b - center * 2.0).normalized()
		var green := SHADE.lerp(SUN, tint + _rng.randf_range(0.22, 0.49))
		_triangle(a, b, upper, (normal + Vector3.UP).normalized(), green)
		_triangle(a, b, lower, (normal + Vector3.UP * 0.2).normalized(), green.darkened(0.19))
		for j in 3:
			var root := a.lerp(b, 0.5).lerp(upper, j * 0.31)
			var direction := normal.rotated(Vector3.UP, _rng.randf_range(-0.5, 0.5))
			var tip := root + direction * radius * _rng.randf_range(0.38, 0.62)
			tip.y += radius * (j * 0.24 - _rng.randf_range(0.05, 0.31))
			var side := direction.cross(Vector3.UP) * radius * 0.16
			var ridge := root.lerp(tip, 0.56) + Vector3.UP * radius * 0.12
			var leaf := green.lightened(_rng.randf_range(0.0, 0.13) + j * 0.05)
			var up := (direction + Vector3.UP * 1.3).normalized()
			_triangle(root, ridge - side, tip, up, leaf)
			_triangle(root, tip, ridge + side, up, leaf.darkened(0.09))


func _banana() -> void:
	var base := Vector3.UP * 0.072
	_branch(Vector3.ZERO, base, 0.017, 0.009)
	for i in 10:
		var direction := _radial(i * 2.4 + _rng.randf_range(-0.14, 0.14))
		var age := i / 9.0
		var side := direction.cross(Vector3.UP)
		var leaf := SUN.lerp(SHADE, age * 0.79)
		var last := base
		var last_width := 0.0
		for j in 7:
			var t := j / 6.0
			var point := base + direction * t * lerpf(0.045, 0.17, age)
			point.y += t * (0.17 - 0.035 * age) - t * t * lerpf(0.032, 0.18, age)
			var width := 0.038 * sin(PI * t) * (0.84 if j == 4 else 1.0)
			if j > 0:
				for sign_side: float in [-1.0, 1.0]:
					var a := last + (side * sign_side - Vector3.UP * 0.36) * last_width
					var b := point + (side * sign_side - Vector3.UP * 0.36) * width
					var normal := (Vector3.UP + side * sign_side * 0.48).normalized()
					var color := leaf.lightened(0.08 if sign_side < 0 else 0.0)
					if j > 1:
						_triangle(last, a, point, normal, color)
					if j < 6:
						_triangle(a, b, point, normal, color)
			last = point
			last_width = width


func _grass() -> void:
	for i in 18:
		var direction := _radial(i * 2.4)
		var root := direction * _rng.randf_range(0.0, 0.017)
		var side := direction.cross(Vector3.UP) * 0.004
		var tip := root + direction * _rng.randf_range(0.01, 0.045)
		tip.y = 0.065 if i == 0 else _rng.randf_range(0.025, 0.064)
		var bend := root.lerp(tip, 0.57) + Vector3.UP * 0.009
		var color := Color("6c932e").lerp(Color("e5c95d"), _rng.randf())
		_quad(root - side, root + side, bend + side * 0.6, bend - side * 0.6,
				Vector3.UP, color.darkened(0.15))
		_triangle(bend - side * 0.6, bend + side * 0.6, tip, Vector3.UP, color)


func _frond() -> void:
	var brown := Color("ad7941")
	var start := Vector3(-0.13, 0.001, 0)
	for i in 12:
		var t := (i + 1) / 12.0
		var end := Vector3(t * 0.26 - 0.13, 0.001 + 0.01 * sin(PI * t), t * t * 0.041)
		var rib := Vector3.BACK * 0.003
		_quad(start - rib, start + rib, end + rib, end - rib, Vector3.UP, brown.lightened(0.16))
		for sign_side: float in [-1.0, 1.0]:
			var width := 0.052 * sin(PI * (t - 0.04)) * _rng.randf_range(0.72, 1.13)
			var tip := end + Vector3(width * 0.65, -end.y * 0.8, width * sign_side)
			_triangle(start, end, tip, Vector3.UP, brown.lightened(_rng.randf_range(0.0, 0.18)))
		start = end


func _branch(start: Vector3, end: Vector3, wide: float, narrow: float) -> void:
	var axis := (end - start).normalized()
	var radial := axis.cross(Vector3.RIGHT).normalized()
	for i in 5:
		var a := radial.rotated(axis, i * TAU / 5.0)
		var b := radial.rotated(axis, (i + 1) * TAU / 5.0)
		_quad(start + a * wide, start + b * wide, end + b * narrow, end + a * narrow,
				(a + b).normalized(), BARK.lightened(i * 0.035))


static func _radial(angle: float) -> Vector3:
	return Vector3(cos(angle), 0.0, sin(angle))


func _quad(a: Vector3, b: Vector3, c: Vector3, d: Vector3, normal: Vector3, color: Color) -> void:
	_triangle(a, b, c, normal, color)
	_triangle(a, c, d, normal, color)


func _triangle(a: Vector3, b: Vector3, c: Vector3, normal: Vector3, color: Color) -> void:
	_tool.set_normal(normal)
	_tool.set_color(color)
	_tool.add_vertex(a)
	# Keep the lit face aligned with its normal on both halves of a leaf.
	if (c - a).cross(b - a).dot(normal) >= 0.0:
		_tool.add_vertex(b)
		_tool.add_vertex(c)
	else:
		_tool.add_vertex(c)
		_tool.add_vertex(b)
