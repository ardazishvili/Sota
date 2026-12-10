@tool
extends RefCounted

enum Biome { PLAIN, HILL, MOUNTAIN, WATER }

const PALM = preload("res://assets/vegetation/archipelago_palm.glb")
const GRASS = preload("res://assets/vegetation/coastal_grass.glb")
const SPRUCE = preload("res://assets/vegetation/alpine_spruce.glb")
const SHRUB = preload("res://assets/vegetation/alpine_shrub.glb")
const BROADLEAF = preload("res://assets/vegetation/temperate_broadleaf.tscn")
const ACACIA = preload("res://assets/vegetation/savanna_acacia.tscn")
const CACTUS = preload("res://assets/vegetation/desert_cactus.tscn")


static func reset_layer(grid: Node3D) -> Node3D:
	var previous := grid.get_node_or_null("Vegetation")
	if previous != null:
		previous.free()

	var layer := Node3D.new()
	layer.name = "Vegetation"
	# Grid regeneration clears its regular children.
	grid.add_child(layer, false, Node.INTERNAL_MODE_BACK)
	return layer


static func place(layer: Node3D, mesh: SotaMesh, diameter: float, corners: PackedVector3Array,
		biome: int, asset: PackedScene, rng: RandomNumberGenerator, peak_clearance: float = 0.0) -> void:
	var center := Vector3.ZERO
	for corner in corners:
		center += corner
	center /= corners.size()
	var jitter := Vector3(rng.randf_range(-0.2, 0.2), 0, rng.randf_range(-0.2, 0.2))
	var ground: Variant = _find_ground(mesh, center + jitter * diameter)
	if ground == null or ground.y < 0:
		return
	if peak_clearance > 0.0 and _is_near_peak(mesh, ground, diameter * peak_clearance):
		return
	if biome == Biome.MOUNTAIN:
		var bounds := mesh.get_aabb()
		var lower_slope_limit := bounds.position.y + bounds.size.y * 0.35
		if ground.y >= lower_slope_limit:
			return

	var plant := asset.instantiate() as Node3D
	var base_scale := 0.55
	var is_tree := false
	if asset == PALM:
		base_scale = 0.134
		is_tree = true
	elif asset == SPRUCE:
		base_scale = 0.13
		is_tree = true
	elif asset == SHRUB:
		base_scale = 0.19 if biome == Biome.MOUNTAIN else 0.30
	elif asset == BROADLEAF:
		base_scale = 0.16
		is_tree = true
	elif asset == ACACIA:
		base_scale = 0.18
		is_tree = true
	elif asset == CACTUS:
		base_scale = 0.23
	plant.position = ground
	plant.rotation.y = rng.randf_range(0, TAU)
	var size_variation := 1.0 if is_tree else rng.randf_range(0.82, 1.18)
	plant.scale = Vector3.ONE * diameter * base_scale * size_variation
	layer.add_child(plant)


static func _is_near_peak(mesh: SotaMesh, point: Vector3, clearance: float) -> bool:
	var bounds := mesh.get_aabb()
	if is_zero_approx(bounds.size.y):
		return false
	var crest_height := bounds.position.y + bounds.size.y * 0.70
	var clearance_squared := clearance * clearance
	for vertex in mesh.get_vertices():
		if vertex.y >= crest_height and Vector2(vertex.x - point.x, vertex.z - point.z).length_squared() <= clearance_squared:
			return true
	return false


static func _find_ground(mesh: SotaMesh, point: Vector3) -> Variant:
	var vertices := mesh.get_vertices()
	var origin := Vector3(point.x, mesh.get_aabb().end.y + 1.0, point.z)
	for index in range(0, vertices.size(), 3):
		var a := vertices[index]
		var b := vertices[index + 1]
		var c := vertices[index + 2]
		var hit: Variant = Geometry3D.ray_intersects_triangle(origin, Vector3.DOWN, a, b, c)
		if hit != null:
			var normal := (b - a).cross(c - a).normalized()
			if absf(normal.y) >= 0.65:
				return hit
			return null
	return null
