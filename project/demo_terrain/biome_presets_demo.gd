@tool
extends Node3D

enum Biome { PLAIN, HILL, MOUNTAIN, WATER }
enum Terrain { ARCHIPELAGO, ROLLING_HILLS, ALPINE }

const PALM = preload("res://assets/vegetation/archipelago_palm.glb")
const GRASS = preload("res://assets/vegetation/coastal_grass.glb")
const SPRUCE = preload("res://assets/vegetation/alpine_spruce.glb")
const SHRUB = preload("res://assets/vegetation/alpine_shrub.glb")

@onready var _grids: Array[HexagonalRidgeHexGrid] = [$Archipelago, $RollingHills, $Alpine]

var _refresh_pending := false


func _ready() -> void:
	for grid in _grids:
		grid.biome_preview_changed.connect(_queue_placement)
	_queue_placement()


func _queue_placement() -> void:
	if not _refresh_pending:
		_refresh_pending = true
		_place_vegetation.call_deferred()


func _place_vegetation() -> void:
	_refresh_pending = false
	if not is_inside_tree():
		return

	var rng := RandomNumberGenerator.new()
	for terrain in _grids.size():
		var grid := _grids[terrain]
		var previous := grid.get_node_or_null("Vegetation")
		if previous != null:
			previous.free()

		var vegetation := Node3D.new()
		vegetation.name = "Vegetation"
		# Grid regeneration clears its regular children. The layer is rebuilt after its signal.
		grid.add_child(vegetation, false, Node.INTERNAL_MODE_BACK)

		var tiles := grid.get_biome_preview_tiles()
		var meshes := grid.get_hex_meshes()
		for index in tiles.size():
			# Seed each tile separately so changes on one tile do not reshuffle the others.
			rng.seed = 137 + terrain * 104729 + index * 257
			var biome: int = tiles[index][0]
			var asset := _choose_plant(terrain, biome, rng.randf())
			if asset == null:
				continue

			var center := Vector3.ZERO
			for corner: Vector3 in tiles[index][1]:
				center += corner
			center /= tiles[index][1].size()
			var jitter := Vector3(rng.randf_range(-0.2, 0.2), 0, rng.randf_range(-0.2, 0.2))
			var mesh: SotaMesh = meshes[index]
			var ground: Variant = _find_ground(mesh, center + jitter * grid.get_diameter())
			if ground == null or ground.y < 0:
				continue
			if biome == Biome.MOUNTAIN:
				var bounds := mesh.get_aabb()
				var lower_slope_limit := bounds.position.y + bounds.size.y * 0.35
				if ground.y >= lower_slope_limit:
					continue

			var plant := asset.instantiate() as Node3D
			var base_scale := 0.55
			if asset == PALM:
				base_scale = 0.21
			elif asset == SPRUCE:
				base_scale = 0.13
			elif asset == SHRUB:
				base_scale = 0.19 if biome == Biome.MOUNTAIN else 0.30
			plant.position = ground
			plant.rotation.y = rng.randf_range(0, TAU)
			plant.scale = Vector3.ONE * grid.get_diameter() * base_scale * rng.randf_range(0.82, 1.18)
			vegetation.add_child(plant)


func _choose_plant(terrain: int, biome: int, roll: float) -> PackedScene:
	if biome == Biome.WATER:
		return null
	match terrain:
		Terrain.ARCHIPELAGO:
			if biome == Biome.PLAIN:
				if roll < 0.32:
					return PALM
				if roll < 0.62:
					return GRASS
			elif biome == Biome.HILL and roll < 0.38:
				return GRASS
		Terrain.ROLLING_HILLS:
			if biome == Biome.HILL and roll < 0.34:
				return SHRUB
			if biome == Biome.PLAIN and roll < 0.42:
				return GRASS
		Terrain.ALPINE:
			if biome == Biome.PLAIN or biome == Biome.HILL:
				if roll < 0.4:
					return SPRUCE
				if roll < 0.65:
					return SHRUB
			elif biome == Biome.MOUNTAIN and roll < 0.2:
				return SHRUB
	return null


func _find_ground(mesh: SotaMesh, point: Vector3) -> Variant:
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
