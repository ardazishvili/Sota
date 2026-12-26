@tool
extends RefCounted

# A small set of reusable silhouettes, built once per scene.
const LEANS := [0.07, 0.32, 0.18, 0.42, 0.23]
const SIDES := 8
const BARK := Color("966844")
const LEAF := Color("398542")
const YOUNG := Color("92bc43")


static func build(variant: int) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 604 + variant
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	tool.set_smooth_group(-1)
	var height := rng.randf_range(0.65, 0.94)
	var crown := _trunk(tool, height, LEANS[variant], rng)
	var spread := rng.randf_range(0.31, 0.41)
	for i in 15:
		var age := float(i) / 14.0
		var angle := i * 2.4 + rng.randf_range(-0.15, 0.15)
		var direction := Vector3(cos(angle), 0.0, sin(angle))
		var length := spread * rng.randf_range(0.85, 1.1) * lerpf(0.50, 1.0, sin(age * 2.4))
		_frond(tool, crown, direction, length, age, rng)
	for i in 4:
		var angle := float(i) * TAU / 4.0
		var center := crown + Vector3(0.037 * cos(angle), -0.035 - 0.01 * (i % 2), 0.037 * sin(angle))
		_nut(tool, center)
	tool.generate_normals()
	var material := StandardMaterial3D.new()
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.roughness = 0.87
	tool.set_material(material)
	return tool.commit()


static func _trunk(tool: SurfaceTool, height: float, lean: float, rng: RandomNumberGenerator) -> Vector3:
	var previous := PackedVector3Array()
	var center := Vector3.ZERO
	var bend := rng.randf_range(-0.08, 0.08)
	for i in 19:
		var t := float(i) / 18.0
		center = Vector3(lean * smoothstep(0.0, 1.0, t), lerpf(-0.045, height, t), bend * sin(t * PI))
		var radius := 0.026 - 0.010 * t + 0.016 * pow(1.0 - t, 10.0)
		var ring := PackedVector3Array()
		for j in SIDES:
			var a := TAU * j / SIDES
			ring.append(center + Vector3(cos(a), 0.0, sin(a)) * radius)
		if i > 0:
			tool.set_color(BARK.lightened(0.11 if i % 2 else 0.0))
			for j in SIDES:
				_quad(tool, previous[j - 1], previous[j], ring[j], ring[j - 1])
		previous = ring
	return center


static func _frond(tool: SurfaceTool, origin: Vector3, direction: Vector3, length: float,
		age: float, rng: RandomNumberGenerator) -> void:
	var side := direction.cross(Vector3.UP)
	var tint := YOUNG.lerp(LEAF, smoothstep(0.0, 0.65, age)).darkened(age * 0.19)
	var lift := lerpf(0.33, 0.10, age)
	var fall := lerpf(0.09, 0.37, age)
	var curve := rng.randf_range(-0.065, 0.065)
	var start := origin
	for j in 12:
		var t := (j + 1) / 12.0
		var end := origin + direction * length * t + Vector3.UP * (lift * t - fall * t * t)
		end += side * curve * t * t
		var rib := side * lerpf(0.009, 0.002, t)
		tool.set_color(tint.lightened(0.07))
		_quad(tool, start - rib, start + rib, end + rib, end - rib)
		# Swept leaflets part at their tips and fold down from the midrib.
		var width := 0.062 * pow(sin(PI * (t - 0.04)), 0.6)
		for sign_side in [-1.0, 1.0]:
			var wing: Vector3 = side * sign_side * width * rng.randf_range(0.75, 1.13)
			var tip := wing + direction * width * 0.85 - Vector3.UP * width * (0.50 + age * 0.33)
			tool.set_color(tint.lightened(rng.randf_range(0.0, 0.08)))
			_quad(tool, start, end, end + tip, start.lerp(end, rng.randf_range(0.12, 0.64)) + tip * 0.92)
		start = end


static func _nut(tool: SurfaceTool, center: Vector3) -> void:
	tool.set_color(Color("98702e"))
	for i in 6:
		var a := TAU * i / 6.0
		var b := TAU * (i + 1) / 6.0
		_quad(tool, center + Vector3.UP * 0.03, center + Vector3(cos(a), 0, sin(a)) * 0.023,
				center - Vector3.UP * 0.03, center + Vector3(cos(b), 0, sin(b)) * 0.023)


static func _quad(tool: SurfaceTool, a: Vector3, b: Vector3, c: Vector3, d: Vector3) -> void:
	for point: Vector3 in [a, b, c, a, c, d]:
		tool.add_vertex(point)
