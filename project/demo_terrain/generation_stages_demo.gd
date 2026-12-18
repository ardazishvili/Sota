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
const RUNOFF_COLORS := [Color("a58b5e"), Color("65a2b3"), Color("264d86")]
const GENERATED_LAKE_COLOR := Color("47a6d9")
const MARSH_COLOR := Color("849f4e")
const TEMPERATURE_SCRIPT = preload("res://demo_terrain/generation_temperature.gd")

@onready var _base_terrain: HexagonalRidgeHexGrid = $BaseTerrain
@onready var _initial_water_bodies: HexagonalRidgeHexGrid = $InitialWaterBodies
@onready var _shorelines: MeshInstance3D = $WaterShorelines
@onready var _temperature_terrain: HexagonalRidgeHexGrid = $TemperatureTerrain
@onready var _temperature_shorelines: MeshInstance3D = $TemperatureShorelines
@onready var _atmosphere_terrain: HexagonalRidgeHexGrid = $AtmosphereTerrain
@onready var _atmosphere_shorelines: MeshInstance3D = $AtmosphereShorelines
@onready var _drainage_terrain: HexagonalRidgeHexGrid = $DrainageTerrain
@onready var _drainage_shorelines: MeshInstance3D = $DrainageShorelines
@onready var _drainage_arrows: MeshInstance3D = $DrainageArrows
@onready var _basin_terrain: HexagonalRidgeHexGrid = $BasinTerrain
@onready var _basin_shorelines: MeshInstance3D = $BasinShorelines
@onready var _basin_arrows: MeshInstance3D = $BasinArrows
@onready var _generated_lakes: MeshInstance3D = $GeneratedLakes
@onready var _generated_marshes: MeshInstance3D = $GeneratedMarshes
@onready var _overflow_paths: MeshInstance3D = $OverflowPaths
@onready var _channel_terrain: HexagonalRidgeHexGrid = $ChannelTerrain
@onready var _channel_shorelines: MeshInstance3D = $ChannelShorelines
@onready var _channel_arrows: MeshInstance3D = $ChannelArrows
@onready var _channel_lakes: MeshInstance3D = $ChannelLakes
@onready var _channel_marshes: MeshInstance3D = $ChannelMarshes
@onready var _channel_overflow: MeshInstance3D = $ChannelOverflow
@onready var _river_channels: MeshInstance3D = $RiverChannels
@onready var _local_terrain: HexagonalRidgeHexGrid = $LocalMoistureTerrain
@onready var _local_shorelines: MeshInstance3D = $LocalMoistureShorelines
@onready var _local_lakes: MeshInstance3D = $LocalMoistureLakes
@onready var _local_marshes: MeshInstance3D = $LocalMoistureMarshes
@onready var _local_overflow: MeshInstance3D = $LocalMoistureOverflow
@onready var _local_channels: MeshInstance3D = $LocalMoistureChannels

var temperature_field := PackedFloat32Array()
var atmospheric_moisture_field := PackedFloat32Array()
var precipitation_field := PackedFloat32Array()
var drainage_fields := {}
var basin_fields := {}
var river_fields := {}
var local_moisture_fields := {}


func _ready() -> void:
	_base_terrain.biome_preview_changed.connect(_refresh_base_terrain_colors)
	_initial_water_bodies.biome_preview_changed.connect(_refresh_water_bodies)
	_temperature_terrain.climate_overlay_changed.connect(_refresh_temperature_field)
	_atmosphere_terrain.climate_overlay_changed.connect(_refresh_atmosphere)
	_drainage_terrain.climate_overlay_changed.connect(_refresh_drainage)
	_basin_terrain.climate_overlay_changed.connect(_refresh_basins)
	_channel_terrain.climate_overlay_changed.connect(_refresh_channels)
	_channel_terrain.biome_preview_changed.connect(_refresh_channels)
	_local_terrain.climate_overlay_changed.connect(_refresh_local_moisture)
	_local_terrain.biome_preview_changed.connect(_refresh_local_moisture)
	_refresh_base_terrain_colors()
	_refresh_water_bodies()
	_refresh_temperature_field()
	_refresh_atmosphere()
	_refresh_drainage()
	_refresh_basins()
	_refresh_channels()
	_refresh_local_moisture()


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


func _apply_water_colors(grid: HexagonalRidgeHexGrid, shoreline_overlay: MeshInstance3D,
		features: Dictionary = {}) -> void:
	_apply_biome_colors(grid)
	if features.is_empty():
		features = grid.get_water_feature_preview()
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


func _refresh_drainage() -> void:
	_apply_water_colors(_drainage_terrain, _drainage_shorelines)
	drainage_fields = _drainage_terrain.call("get_drainage_fields")
	_apply_scalar_colors(_drainage_terrain, drainage_fields.normalized_runoff, RUNOFF_COLORS)
	_draw_drainage_arrows(_drainage_terrain, _drainage_arrows, drainage_fields)


func _refresh_basins() -> void:
	basin_fields = _basin_terrain.call("get_basin_fields")
	if basin_fields.is_empty():
		_apply_water_colors(_basin_terrain, _basin_shorelines)
		for overlay in [_basin_arrows, _generated_lakes, _generated_marshes, _overflow_paths]:
			overlay.mesh = null
		return
	var submerged := _apply_basin_colors(_basin_terrain, _basin_shorelines, basin_fields)
	_draw_drainage_arrows(_basin_terrain, _basin_arrows, basin_fields.drainage, submerged)
	_set_basin_surface(_basin_terrain, _generated_lakes, basin_fields.lake_vertices)
	_set_basin_surface(_basin_terrain, _generated_marshes, basin_fields.marsh_vertices)
	_draw_overflow_paths(_basin_terrain, _overflow_paths, basin_fields.water_features.basins)


func _apply_basin_colors(grid: HexagonalRidgeHexGrid, shoreline_overlay: MeshInstance3D,
		fields: Dictionary, scalar_field: PackedFloat32Array = PackedFloat32Array(),
		palette: Array = RUNOFF_COLORS) -> PackedInt32Array:
	var features: Dictionary = fields.water_features
	_apply_water_colors(grid, shoreline_overlay, features)
	_apply_scalar_colors(grid, fields.drainage.normalized_runoff if scalar_field.is_empty() else scalar_field, palette)
	var meshes := grid.get_hex_meshes()
	var submerged := PackedInt32Array()
	for basin: Dictionary in features.basins:
		var color := MARSH_COLOR if basin.marsh else GENERATED_LAKE_COLOR
		for index: int in basin.tiles:
			var material := meshes[index].material as ShaderMaterial
			material.set_shader_parameter("biome_color", color)
			submerged.append(index)
	return submerged


func _refresh_channels() -> void:
	river_fields = _channel_terrain.call("get_river_fields")
	if river_fields.is_empty():
		_apply_water_colors(_channel_terrain, _channel_shorelines)
		for overlay in [_channel_arrows, _channel_lakes, _channel_marshes, _channel_overflow, _river_channels]:
			overlay.mesh = null
		return
	var excluded := _apply_basin_colors(_channel_terrain, _channel_shorelines, river_fields)
	var channels: PackedInt32Array = river_fields.water_features.rivers
	var selected_sources := PackedInt32Array()
	for index in range(0, channels.size(), 2):
		selected_sources.append(channels[index])
	excluded.append_array(selected_sources)
	_draw_drainage_arrows(_channel_terrain, _channel_arrows, river_fields.drainage, excluded)
	_set_basin_surface(_channel_terrain, _channel_lakes, river_fields.lake_vertices)
	_set_basin_surface(_channel_terrain, _channel_marshes, river_fields.marsh_vertices)
	_draw_overflow_paths(_channel_terrain, _channel_overflow, river_fields.water_features.basins, selected_sources)
	_draw_river_channels(_channel_terrain, _river_channels, river_fields)


func _refresh_local_moisture() -> void:
	local_moisture_fields = _local_terrain.call("get_local_moisture_fields")
	if local_moisture_fields.is_empty():
		_apply_water_colors(_local_terrain, _local_shorelines)
		for overlay in [_local_lakes, _local_marshes, _local_overflow, _local_channels]:
			overlay.mesh = null
		return
	_apply_basin_colors(_local_terrain, _local_shorelines, local_moisture_fields,
			local_moisture_fields.local_moisture, MOISTURE_COLORS)
	_set_basin_surface(_local_terrain, _local_lakes, local_moisture_fields.lake_vertices)
	_set_basin_surface(_local_terrain, _local_marshes, local_moisture_fields.marsh_vertices)
	var selected := PackedInt32Array()
	var channels: PackedInt32Array = local_moisture_fields.water_features.rivers
	for index in range(0, channels.size(), 2):
		selected.append(channels[index])
	_draw_overflow_paths(_local_terrain, _local_overflow, local_moisture_fields.water_features.basins, selected)
	_draw_river_channels(_local_terrain, _local_channels, local_moisture_fields)


func _draw_river_channels(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, fields: Dictionary) -> void:
	overlay.position = grid.position
	var channels: PackedInt32Array = fields.water_features.rivers
	if channels.is_empty():
		overlay.mesh = null
		return
	var centers := TEMPERATURE_SCRIPT.tile_centers(grid.get_biome_preview_tiles())
	var meshes := grid.get_hex_meshes()
	var diameter := grid.get_diameter()
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for index in range(0, channels.size(), 2):
		var source := channels[index]
		var destination := channels[index + 1]
		var first := _surface_center(centers[source], meshes[source])
		var last := _surface_center(centers[destination], meshes[destination])
		var crossing := (first + last) * 0.5
		if fields.wet_tiles.has(source) and fields.wet_tiles.has(destination):
			first = first.lerp(crossing, 0.75)
			last = last.lerp(crossing, 0.75)
		elif fields.wet_tiles.has(source):
			first = crossing
		elif fields.wet_tiles.has(destination):
			last = crossing
		var direction := last - first
		direction.y = 0.0
		var half_width := diameter * lerpf(0.035, 0.09, fields.drainage.normalized_runoff[source])
		half_width *= grid.get_river_width_scale()
		var side := direction.normalized().cross(Vector3.UP) * half_width
		for point: Vector3 in [first - side, last - side, last + side,
				first - side, last + side, first + side]:
			mesh.surface_add_vertex(point)
	mesh.surface_end()
	overlay.mesh = mesh


func _set_basin_surface(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, vertices: PackedVector3Array) -> void:
	overlay.position = grid.position
	if vertices.is_empty():
		overlay.mesh = null
		return
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	overlay.mesh = mesh


func _draw_overflow_paths(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, basins: Array,
		selected: PackedInt32Array = PackedInt32Array()) -> void:
	var centers := TEMPERATURE_SCRIPT.tile_centers(grid.get_biome_preview_tiles())
	var diameter := grid.get_diameter()
	var mesh := ImmediateMesh.new()
	var has_overflow := false
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for basin: Dictionary in basins:
		var path: PackedInt32Array = basin.overflow
		for index in range(1, path.size()):
			if selected.has(path[index - 1]):
				continue
			var tail := centers[path[index - 1]]
			var tip := centers[path[index]]
			tail.y = basin.surface_elevation + 0.06
			tip.y = tail.y
			_append_arrow(mesh, tail, tip, diameter, 0.045)
			has_overflow = true
	overlay.position = grid.position
	if has_overflow:
		mesh.surface_end()
		overlay.mesh = mesh
	else:
		overlay.mesh = null


func _draw_drainage_arrows(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, fields: Dictionary,
		excluded: PackedInt32Array = PackedInt32Array()) -> void:
	overlay.position = grid.position
	var centers := TEMPERATURE_SCRIPT.tile_centers(grid.get_biome_preview_tiles())
	var meshes := grid.get_hex_meshes()
	var diameter := grid.get_diameter()
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	var has_arrows := false
	for index in fields.downstream.size():
		if fields.contributing_tiles[index] == 0 or excluded.has(index):
			continue
		has_arrows = true
		var center := _surface_center(centers[index], meshes[index])
		var destination: int = fields.downstream[index]
		if destination < 0:
			var east := Vector3.RIGHT * diameter * 0.11
			var south := Vector3.BACK * diameter * 0.11
			for point: Vector3 in [center - east, center - south, center + east,
					center - east, center + east, center + south]:
				mesh.surface_add_vertex(point)
			continue
		var direction := centers[destination] - centers[index]
		direction = direction.normalized()
		var tail := center - direction * diameter * 0.23
		var tip := center + direction * diameter * 0.23
		_append_arrow(mesh, tail, tip, diameter, 0.026)
	if has_arrows:
		mesh.surface_end()
		overlay.mesh = mesh
	else:
		overlay.mesh = null


func _surface_center(center: Vector3, mesh: SotaMesh) -> Vector3:
	var nearest := INF
	for vertex: Vector3 in mesh.get_vertices():
		var distance := Vector2(vertex.x - center.x, vertex.z - center.z).length_squared()
		if distance < nearest:
			nearest = distance
			center.y = vertex.y + 0.05
	return center


func _append_arrow(mesh: ImmediateMesh, tail: Vector3, tip: Vector3, diameter: float, width: float) -> void:
	var direction := (tip - tail).normalized()
	var side := direction.cross(Vector3.UP)
	var neck := tip - direction * diameter * 0.15
	var shaft := side * diameter * width
	var head := side * diameter * 0.09
	for point: Vector3 in [tail - shaft, neck - shaft, neck + shaft,
			tail - shaft, neck + shaft, tail + shaft, neck - head, tip, neck + head]:
		mesh.surface_add_vertex(point)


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
