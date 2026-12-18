@tool
extends Node3D

const BIOME_COLORS: Array[Color] = [
	Color("b0bf72"), # Plain
	Color("67905a"), # Hill
	Color("a5a3a0"), # Mountain
	Color("776b58"), # Below sea level
]
const OCEAN_COLOR := Color("497d9b")
const LAKE_COLOR := Color("54b5b4")

@onready var _base_terrain: HexagonalRidgeHexGrid = $BaseTerrain
@onready var _initial_water_bodies: HexagonalRidgeHexGrid = $InitialWaterBodies
@onready var _shorelines: MeshInstance3D = $WaterShorelines


func _ready() -> void:
	_base_terrain.biome_preview_changed.connect(_refresh_base_terrain_colors)
	_initial_water_bodies.biome_preview_changed.connect(_refresh_water_bodies)
	_refresh_base_terrain_colors()
	_refresh_water_bodies()


func _refresh_base_terrain_colors() -> void:
	_apply_biome_colors(_base_terrain)


func _apply_biome_colors(grid: HexagonalRidgeHexGrid) -> void:
	var tiles := grid.get_biome_preview_tiles()
	var meshes := grid.get_hex_meshes()
	for index in meshes.size():
		var biome: int = tiles[index][0]
		var material := meshes[index].material as ShaderMaterial
		material.set_shader_parameter("biome_color", BIOME_COLORS[biome])


func _refresh_water_bodies() -> void:
	_apply_biome_colors(_initial_water_bodies)
	var features := _initial_water_bodies.get_water_feature_preview()
	var meshes := _initial_water_bodies.get_hex_meshes()
	for body: Dictionary in features.bodies:
		var color := OCEAN_COLOR if body.ocean else LAKE_COLOR
		for index: int in body.tiles:
			var material := meshes[index].material as ShaderMaterial
			material.set_shader_parameter("biome_color", color)
	_draw_shorelines(features.shorelines)


func _draw_shorelines(edges: PackedInt32Array) -> void:
	_shorelines.position = _initial_water_bodies.position
	if edges.is_empty():
		_shorelines.mesh = null
		return
	var tiles := _initial_water_bodies.get_biome_preview_tiles()
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for index in range(0, edges.size(), 2):
		var land: PackedVector3Array = tiles[edges[index]][1]
		var water: PackedVector3Array = tiles[edges[index + 1]][1]
		var shared := PackedVector3Array()
		for corner in land:
			for other in water:
				if corner.is_equal_approx(other):
					shared.append(corner + Vector3.UP * 0.06)
					break
		if shared.size() != 2:
			continue
		var left := shared[0]
		var right := shared[1]
		var across := (right - left).normalized().cross(Vector3.UP) * 0.028
		for point: Vector3 in [left - across, right - across, right + across,
				left - across, right + across, left + across]:
			mesh.surface_add_vertex(point)
	mesh.surface_end()
	_shorelines.mesh = mesh
