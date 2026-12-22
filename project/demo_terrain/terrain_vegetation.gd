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
const PINE = preload("res://assets/vegetation/forest_pine.tscn")
const SEDGE = preload("res://assets/vegetation/forest_sedge.tscn")
const BIRCH = preload("res://assets/vegetation/temperate_birch.tscn")


# Stable asset IDs correspond to terrain/adapters/godot.yaml.
const ASSETS := {
	"palm": PALM, "grass": GRASS, "spruce": SPRUCE, "shrub": SHRUB,
	"broadleaf": BROADLEAF, "acacia": ACACIA, "cactus": CACTUS,
	"pine": PINE, "sedge": SEDGE, "birch": BIRCH,
}


static func reset_layer(grid: Node3D) -> Node3D:
	var previous := grid.get_node_or_null("Vegetation")
	if previous != null:
		previous.free()

	var layer := Node3D.new()
	layer.name = "Vegetation"
	# Grid regeneration clears its regular children.
	grid.add_child(layer, false, Node.INTERNAL_MODE_BACK)
	return layer


static func place(layer: Node3D, mesh: Mesh, diameter: float, corners: PackedVector3Array,
		biome: int, asset: PackedScene, rng: RandomNumberGenerator, peak_clearance: float = 0.0,
		placement_spread: float = 0.2, accept_ground: Callable = Callable()) -> void:
	var center := Vector3.ZERO
	for corner in corners:
		center += corner
	center /= corners.size()
	var jitter := Vector3(rng.randf_range(-placement_spread, placement_spread), 0,
			rng.randf_range(-placement_spread, placement_spread))
	var ground: Variant = _find_ground(mesh, center + jitter * diameter)
	if ground == null or ground.y < 0:
		return
	if accept_ground.is_valid() and not accept_ground.call(ground):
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
	elif asset == PINE:
		base_scale = 0.115
		is_tree = true
	elif asset == SEDGE:
		base_scale = 0.22
	elif asset == BIRCH:
		base_scale = 0.14
		is_tree = true
	elif asset == GRASS:
		base_scale = 0.35
	plant.position = ground
	plant.rotation.y = rng.randf_range(0, TAU)
	var horizontal_variation: float
	var vertical_variation: float
	if is_tree:
		horizontal_variation = rng.randf_range(0.88, 1.12)
		vertical_variation = rng.randf_range(0.84, 1.18)
	else:
		horizontal_variation = rng.randf_range(0.78, 1.22)
		vertical_variation = rng.randf_range(0.78, 1.24)
	plant.scale = (
		Vector3(horizontal_variation, vertical_variation, horizontal_variation)
		* diameter * base_scale
	)
	layer.add_child(plant)


static func _is_near_peak(mesh: Mesh, point: Vector3, clearance: float) -> bool:
	var bounds := mesh.get_aabb()
	if is_zero_approx(bounds.size.y):
		return false
	var crest_height := bounds.position.y + bounds.size.y * 0.70
	var clearance_squared := clearance * clearance
	for vertex in _mesh_vertices(mesh):
		if vertex.y >= crest_height and Vector2(vertex.x - point.x, vertex.z - point.z).length_squared() <= clearance_squared:
			return true
	return false


static func _find_ground(mesh: Mesh, point: Vector3) -> Variant:
	var vertices := _mesh_vertices(mesh)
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


static func _mesh_vertices(mesh: Mesh) -> PackedVector3Array:
	if mesh is SotaMesh:
		return mesh.get_vertices()
	return mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]


static func choose_plant(cover: int, roll: float) -> PackedScene:
	match cover:
		ClimateSettings.LAND_COVER_BOREAL_FOREST:
			if roll < 0.31:
				return SPRUCE
			if roll < 0.55:
				return PINE
			if roll < 0.73:
				return SHRUB
			if roll < 0.92:
				return SEDGE
		ClimateSettings.LAND_COVER_TEMPERATE_FOREST:
			if roll < 0.23:
				return BROADLEAF
			if roll < 0.40:
				return BIRCH
			if roll < 0.50:
				return SPRUCE
			if roll < 0.63:
				return SHRUB
			if roll < 0.86:
				return SEDGE
		ClimateSettings.LAND_COVER_TROPICAL_FOREST:
			if roll < 0.38:
				return PALM
			if roll < 0.54:
				return BROADLEAF
			if roll < 0.78:
				return SEDGE
			if roll < 0.92:
				return GRASS
		ClimateSettings.LAND_COVER_SAVANNA:
			if roll < 0.18:
				return ACACIA
			if roll < 0.42:
				return GRASS
		ClimateSettings.LAND_COVER_GRASSLAND:
			if roll < 0.38:
				return GRASS
			if roll < 0.48:
				return SHRUB
		ClimateSettings.LAND_COVER_TUNDRA:
			if roll < 0.20:
				return SHRUB
		ClimateSettings.LAND_COVER_DESERT:
			if roll < 0.08:
				return CACTUS
	return null


static func forest_plant_attempts(cover: int) -> int:
	match cover:
		ClimateSettings.LAND_COVER_BOREAL_FOREST, ClimateSettings.LAND_COVER_TEMPERATE_FOREST:
			return 5
		ClimateSettings.LAND_COVER_TROPICAL_FOREST:
			return 6
	return 0
