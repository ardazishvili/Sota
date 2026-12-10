@tool
extends Node3D

enum Biome { PLAIN, HILL, MOUNTAIN, WATER }
enum Terrain { ARCHIPELAGO, ROLLING_HILLS, ALPINE, RIVER_VALLEYS }

const VEGETATION = preload("res://demo_terrain/terrain_vegetation.gd")

@onready var _grids: Array[HexagonalRidgeHexGrid] = [$Archipelago, $RollingHills, $Alpine, $RiverValleys]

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
		var vegetation := VEGETATION.reset_layer(grid)

		var tiles := grid.get_biome_preview_tiles()
		var meshes := grid.get_hex_meshes()
		for index in tiles.size():
			# Seed each tile separately so changes on one tile do not reshuffle the others.
			rng.seed = 137 + terrain * 104729 + index * 257
			var biome: int = tiles[index][0]
			var asset := _choose_plant(terrain, biome, rng.randf())
			if asset == null:
				continue

			VEGETATION.place(vegetation, meshes[index], grid.get_diameter(), tiles[index][1], biome, asset, rng)


func _choose_plant(terrain: int, biome: int, roll: float) -> PackedScene:
	if biome == Biome.WATER:
		return null
	match terrain:
		Terrain.ARCHIPELAGO:
			if biome == Biome.PLAIN:
				if roll < 0.32:
					return VEGETATION.PALM
				if roll < 0.62:
					return VEGETATION.GRASS
			elif biome == Biome.HILL and roll < 0.38:
				return VEGETATION.GRASS
		Terrain.ROLLING_HILLS:
			if biome == Biome.HILL and roll < 0.34:
				return VEGETATION.SHRUB
			if biome == Biome.PLAIN and roll < 0.42:
				return VEGETATION.GRASS
		Terrain.ALPINE:
			if biome == Biome.PLAIN or biome == Biome.HILL:
				if roll < 0.4:
					return VEGETATION.SPRUCE
				if roll < 0.65:
					return VEGETATION.SHRUB
			elif biome == Biome.MOUNTAIN and roll < 0.2:
				return VEGETATION.SHRUB
		Terrain.RIVER_VALLEYS:
			if biome == Biome.PLAIN and roll < 0.16:
				return VEGETATION.BROADLEAF
			if biome == Biome.HILL and roll < 0.22:
				return VEGETATION.SPRUCE
	return null
