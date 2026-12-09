@tool
extends Node3D

const WATER_BIOME := 3

@onready var _terrain: RectRidgeHexGrid = $Terrain


func _ready() -> void:
	var width := _terrain.get_width()
	var height := _terrain.get_height()
	var relief := _terrain.get_hex_noise()
	var lake_center := Vector2(width - 1, height - 1) * 0.5
	var biomes := PackedStringArray()
	for row in height:
		for col in width:
			var offset := Vector2(col, row) - lake_center
			var distance := Vector2(offset.x * 0.88, offset.y).length()
			var shore_variation := relief.get_noise_2d(col * 8.0, row * 8.0) * 1.6
			biomes.append("W" if distance + shore_variation < 3.2 else "P")
	_terrain.biome_preview_changed.connect(_apply_water_materials)
	_terrain.set_biomes("".join(biomes), height, width)


func _apply_water_materials() -> void:
	var tiles := _terrain.get_biome_preview_tiles()
	var meshes := _terrain.get_hex_meshes()
	for index in meshes.size():
		var material := meshes[index].material as ShaderMaterial
		material.set_shader_parameter("water_override", 1 if tiles[index][0] == WATER_BIOME else 0)
