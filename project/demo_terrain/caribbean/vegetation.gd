@tool
extends Node3D

const Flora := preload("flora.gd")
const VARIANTS := {"Tree": 5, "Shrub": 4, "Banana": 3, "Mangrove": 2}

var placements := {}
var _batches := {}
var _rng := RandomNumberGenerator.new()
var _groves := FastNoiseLite.new()


func populate(surfaces: Dictionary, land_seed: int, level: float, palms: Node3D, sheltered: Callable) -> void:
	_rng.seed = land_seed + 751
	_groves.seed = land_seed
	_groves.frequency = 0.63
	_groves.fractal_octaves = 3
	placements = {}
	for kind: String in VARIANTS:
		for variant in VARIANTS[kind]:
			var id := kind + str(variant)
			placements[id] = []
			if not _batches.has(id):
				var batch := MultiMeshInstance3D.new()
				batch.name = id
				batch.multimesh = MultiMesh.new()
				batch.multimesh.transform_format = MultiMesh.TRANSFORM_3D
				batch.multimesh.mesh = Flora.build(kind, variant)
				add_child(batch)
				_batches[id] = batch.multimesh

	var canopy := {}
	var understory := {}
	for palm: Node3D in palms.get_children():
		var p := Vector2(palm.position.x, palm.position.z)
		_reserve(canopy, p, 0.31)
	for arrays: Array in surfaces.values():
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var uv: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
		var rock: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV2]
		for i in range(0, vertices.size(), 3):
			var a := vertices[i]
			var b := vertices[i + 1]
			var c := vertices[i + 2]
			var base := (a + b + c) / 3.0
			if base.y <= level or absf((b - a).cross(c - a).normalized().y) < 0.87:
				continue
			var beach := (uv[i] + uv[i + 1] + uv[i + 2]) / 3.0
			var p := Vector2(base.x, base.z)
			if beach.x < 0.33:
				if beach.x > 0.14 and beach.y < 0.36 and rock[i].x < 0.15 and _rng.randf() < 0.19:
					if sheltered.call(p) and _reserve(canopy, p, 0.31):
						_plant("Mangrove", base, 1.0)
				continue
			if beach.x < beach.y + 0.17 or (beach.x < 0.84 and rock[i].x > 0.35):
				continue
			var cover := smoothstep(-0.19, 0.31, _groves.get_noise_2dv(p))
			if _rng.randf() < 0.25 * cover and _reserve(canopy, p, 0.31):
				_plant("Tree", base, 0.60 + cover * 0.32)
			elif _rng.randf() < 0.18 * cover and _reserve(understory, p, 0.15):
				_plant("Banana" if _rng.randf() < 0.32 else "Shrub", base, 1.0)

	for id: String in placements:
		var mesh: MultiMesh = _batches[id]
		mesh.instance_count = placements[id].size()
		for i in mesh.instance_count:
			mesh.set_instance_transform(i, placements[id][i])


# A sparse spatial grid keeps spacing checks local across tile edges.
func _reserve(grid: Dictionary, point: Vector2, gap: float) -> bool:
	var cell := Vector2i((point / gap).floor())
	for x in range(-1, 2):
		for y in range(-1, 2):
			var key := cell + Vector2i(x, y)
			if grid.has(key) and point.distance_squared_to(grid[key]) < gap * gap:
				return false
	if grid.has(cell):
		return false
	grid[cell] = point
	return true


func _plant(kind: String, base: Vector3, size: float) -> void:
	var id := kind + str(_rng.randi_range(0, VARIANTS[kind] - 1))
	var rotation := Basis(Vector3.UP, _rng.randf_range(-PI, PI))
	var scale_factor := size * _rng.randf_range(0.78, 1.22)
	placements[id].append(Transform3D(rotation.scaled(Vector3.ONE * scale_factor / get_parent().scale), base))
