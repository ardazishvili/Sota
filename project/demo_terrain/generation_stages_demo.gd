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
const TEMPERATURE_COLORS := [Color("3869b5"), Color("f3df9c"), Color("b73326")]
const MOISTURE_COLORS := [Color("b5783c"), Color("dce8de"), Color("176b79")]

@onready var _base_terrain: HexagonalRidgeHexGrid = $BaseTerrain
@onready var _initial_water_bodies: HexagonalRidgeHexGrid = $InitialWaterBodies
@onready var _shorelines: MeshInstance3D = $WaterShorelines
@onready var _temperature_terrain: HexagonalRidgeHexGrid = $TemperatureTerrain
@onready var _temperature_shorelines: MeshInstance3D = $TemperatureShorelines
@onready var _atmosphere_terrain: HexagonalRidgeHexGrid = $AtmosphereTerrain
@onready var _atmosphere_shorelines: MeshInstance3D = $AtmosphereShorelines

var temperature_field := PackedFloat32Array()
var atmospheric_moisture_field := PackedFloat32Array()
var precipitation_field := PackedFloat32Array()


func _ready() -> void:
	_base_terrain.biome_preview_changed.connect(_refresh_base_terrain_colors)
	_initial_water_bodies.biome_preview_changed.connect(_refresh_water_bodies)
	_temperature_terrain.climate_overlay_changed.connect(_refresh_temperature_field)
	_atmosphere_terrain.climate_overlay_changed.connect(_refresh_atmosphere)
	_refresh_base_terrain_colors()
	_refresh_water_bodies()
	_refresh_temperature_field()
	_refresh_atmosphere()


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
	_apply_water_colors(_initial_water_bodies, _shorelines)


func _apply_water_colors(grid: HexagonalRidgeHexGrid, shoreline_overlay: MeshInstance3D) -> void:
	_apply_biome_colors(grid)
	var features := grid.get_water_feature_preview()
	var meshes := grid.get_hex_meshes()
	for body: Dictionary in features.bodies:
		var color := OCEAN_COLOR if body.ocean else LAKE_COLOR
		for index: int in body.tiles:
			var material := meshes[index].material as ShaderMaterial
			material.set_shader_parameter("biome_color", color)
	_draw_shorelines(grid, shoreline_overlay, features.shorelines)


func _refresh_temperature_field() -> void:
	_apply_water_colors(_temperature_terrain, _temperature_shorelines)
	temperature_field = _temperature_terrain.call("get_temperature_field")
	_apply_scalar_colors(_temperature_terrain, temperature_field, TEMPERATURE_COLORS)


func _refresh_atmosphere() -> void:
	_apply_water_colors(_atmosphere_terrain, _atmosphere_shorelines)
	var fields: Dictionary = _atmosphere_terrain.call("get_atmospheric_fields")
	atmospheric_moisture_field = fields.moisture
	precipitation_field = fields.precipitation
	_apply_scalar_colors(_atmosphere_terrain, atmospheric_moisture_field, MOISTURE_COLORS)


func _apply_scalar_colors(grid: HexagonalRidgeHexGrid, field: PackedFloat32Array, palette: Array) -> void:
	var tiles := grid.get_biome_preview_tiles()
	var meshes := grid.get_hex_meshes()
	for index in meshes.size():
		if index >= field.size() or tiles[index][0] == 3:
			continue
		var value := field[index] * 2.0
		var lower := mini(int(value), 1)
		var color: Color = palette[lower].lerp(palette[lower + 1], value - lower)
		var material := meshes[index].material as ShaderMaterial
		material.set_shader_parameter("biome_color", color)


func _draw_shorelines(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, edges: PackedInt32Array) -> void:
	overlay.position = grid.position
	if edges.is_empty():
		overlay.mesh = null
		return
	var tiles := grid.get_biome_preview_tiles()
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
	overlay.mesh = mesh
