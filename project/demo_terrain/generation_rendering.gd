@tool
extends Node3D

const CLIMATE = preload("res://addons/sota/climate_palette.gd")
const VISUALS = preload("res://demo_terrain/climate_terrain_visuals.gd")
const SurfaceProfile = preload("res://demo_terrain/climate_surface_profile.gd")
const SurfaceBlend = preload("res://demo_terrain/climate_surface_blend.gd")
const VEGETATION = preload("res://demo_terrain/terrain_vegetation.gd")
const WaterFootprint = preload("res://demo_terrain/generation_water_footprint.gd")
const SHADER = preload("res://demo_terrain/shaders/climate_terrain.gdshader")
const GRASS_TEXTURE = preload("res://demo_terrain/textures/yellow_grass.png")
const SNOW_PATCH_TEXTURE = preload("res://demo_terrain/resources/climate_surfaces/tundra_snow_patches.tres")

@export_range(0.0, 3.0, 0.1) var vegetation_density := 1.0:
	set(value):
		vegetation_density = value
		if is_node_ready() and not _fields.is_empty():
			_refresh_vegetation()
@export var surface_profiles: Dictionary[int, SurfaceProfile] = VISUALS.DEFAULT_SURFACE_PROFILES.duplicate():
	set(value):
		surface_profiles = value
		if is_node_ready():
			_connect_surface_profiles()
			_surface_profile_changed()

var _fields := {}
var _connected_profiles: Array[SurfaceProfile] = []
var _tiles: Array = []
var _substrate_covers := PackedInt32Array()
var _meshes: Array[Mesh] = []
var _diameter := 1.0
var _centers := PackedVector3Array()
var _plant_exclusion: WaterFootprint

@onready var _terrain_surface: Node3D = $TerrainSurface
@onready var _water_surface: MeshInstance3D = $WaterSurface
@onready var _shore_banks: Node3D = $ShoreBanks
@onready var _marsh_surface: MeshInstance3D = $MarshSurface
@onready var _river_surface: MeshInstance3D = $RiverSurface
@onready var _river_mouths: MeshInstance3D = $RiverMouths
@onready var _plants: Node3D = $Vegetation


func _ready() -> void:
	_connect_surface_profiles()


func _connect_surface_profiles() -> void:
	for profile in _connected_profiles:
		profile.changed.disconnect(_surface_profile_changed)
	_connected_profiles.clear()
	for profile in surface_profiles.values():
		if profile != null and not _connected_profiles.has(profile):
			profile.changed.connect(_surface_profile_changed)
			_connected_profiles.append(profile)


func _surface_profile_changed() -> void:
	if not _fields.is_empty():
		_refresh_materials()


func render_final(grid: HexagonalRidgeHexGrid, fields: Dictionary, surface: Node3D) -> void:
	_fields = fields
	_tiles = grid.get_biome_preview_tiles()
	_diameter = grid.get_diameter()
	_centers = grid.call("tile_centers", _tiles)
	_substrate_covers.clear()
	var temperatures: PackedFloat32Array = grid.call("get_temperature_field")
	for index in _tiles.size():
		var cover: int = _fields.land_cover[index] if not _fields.is_empty() else ClimateSettings.LAND_COVER_GRASSLAND
		# Water tiles have no land cover, but their exposed banks still have climate.
		if cover == ClimateSettings.LAND_COVER_NONE:
			cover = grid.call("classify", temperatures[index], _fields.local_moisture[index], grid.get_climate_settings())
		_substrate_covers.append(cover)
	_meshes.clear()
	for child in surface.get_children():
		_meshes.append((child as MeshInstance3D).mesh)
	_clear_children(_terrain_surface)
	_clear_children(_shore_banks)
	for index in _meshes.size():
		var instance := MeshInstance3D.new()
		instance.mesh = _meshes[index]
		# Every classified water tile is drawn as a complete flat hexagon.
		instance.visible = _fields.is_empty() or not _fields.water_levels.has(index)
		_terrain_surface.add_child(instance)
	_refresh_materials()
	_refresh_water()
	_refresh_vegetation()


func _refresh_materials() -> void:
	var classified_tiles := _tiles.duplicate(true)
	var overlay := []
	for index in _tiles.size():
		overlay.append({"land_cover": _substrate_covers[index]})
		if classified_tiles[index][0] == VEGETATION.Biome.WATER:
			classified_tiles[index][0] = VEGETATION.Biome.PLAIN
	var blend := SurfaceBlend.new(surface_profiles, classified_tiles, overlay, 0.16, _diameter, false)
	for index in _terrain_surface.get_child_count():
		var instance := _terrain_surface.get_child(index) as MeshInstance3D
		var cover: int = overlay[index].land_cover
		var material := ShaderMaterial.new()
		material.shader = SHADER
		material.set_shader_parameter("plain_texture", GRASS_TEXTURE)
		material.set_shader_parameter("water_override", 0)
		material.set_shader_parameter("ground_warp", Vector2(0.08 * _diameter, 1.0 / _diameter))
		material.set_shader_parameter("land_cover_color", CLIMATE.COLORS[cover])
		VISUALS.apply_surface(material, surface_profiles.get(cover))
		blend.apply(material, index)
		if not _fields.is_empty() and _fields.snow[index]:
			material.set_shader_parameter("snow_patch_texture", SNOW_PATCH_TEXTURE)
			material.set_shader_parameter("use_snow_patches", true)
			if _tiles[index][0] == VEGETATION.Biome.MOUNTAIN:
				var bounds := instance.mesh.get_aabb()
				material.set_shader_parameter("mountain_snowline", Vector2(
						bounds.position.y + bounds.size.y * 0.43, bounds.position.y + bounds.size.y * 0.76))
		instance.material_override = material
	for bank in _shore_banks.get_children():
		bank.material_override = _terrain_surface.get_child(bank.get_meta("land_tile")).material_override


func _refresh_water() -> void:
	_water_surface.mesh = null
	_marsh_surface.mesh = null
	_river_surface.mesh = null
	_river_mouths.mesh = null
	_plant_exclusion = null
	_clear_children(_shore_banks)
	if _fields.is_empty():
		return
	var water: PackedVector3Array = _fields.water_vertices
	_water_surface.mesh = _surface_mesh(water)
	_marsh_surface.mesh = _surface_mesh(_fields.marsh_vertices)
	var mouths := PackedVector3Array()
	_append_shore_banks(mouths)
	_river_surface.mesh = _surface_mesh(_fields.river_vertices)
	_river_mouths.mesh = _surface_mesh(mouths)
	var wet_surface := water.duplicate()
	wet_surface.append_array(_fields.marsh_vertices)
	wet_surface.append_array(_fields.river_vertices)
	_plant_exclusion = WaterFootprint.new(wet_surface, _diameter * 0.25)


# Join each dry terrain edge to its adjacent flat water hexagon without moving
# the final land vertices or leaving gaps at different water elevations.
func _append_shore_banks(mouths: PackedVector3Array) -> void:
	var vertices_by_tile := {}
	var shorelines: PackedInt32Array = _fields.water_features.shorelines
	var river_vertices: PackedVector3Array = _fields.river_vertices
	for edge_index in range(0, shorelines.size(), 2):
		var land := shorelines[edge_index]
		var water := shorelines[edge_index + 1]
		var level: float = _fields.water_levels[water]
		var drop_offset := (_centers[water] - _centers[land]).slide(Vector3.UP).normalized() * _diameter * 0.002
		var shared := PackedVector2Array()
		for first: Vector3 in _tiles[land][1]:
			for second: Vector3 in _tiles[water][1]:
				if first.is_equal_approx(second):
					shared.append(_point_2d(first))
					break
		if shared.size() != 2:
			continue
		var direction := shared[1] - shared[0]
		var edge_length_squared := direction.length_squared()
		var samples := {}
		for vertex: Vector3 in _fields.final_vertices[land]:
			var point := _point_2d(vertex)
			var along := (point - shared[0]).dot(direction) / edge_length_squared
			if along >= -0.00001 and along <= 1.00001 and point.distance_to(shared[0] + direction * along) <= _diameter * 0.00001:
				samples[roundi(clampf(along, 0.0, 1.0) * 100000)] = vertex
		var order: Array = samples.keys()
		order.sort()
		var bank: PackedVector3Array = vertices_by_tile.get(land, PackedVector3Array())
		for index in range(1, order.size()):
			_append_bank_quad(bank, samples[order[index - 1]], samples[order[index]], level)
		vertices_by_tile[land] = bank
		# Extend native ribbon edges down the shore where a river meets a water tile.
		for index in range(0, river_vertices.size(), 3):
			for corner in 3:
				var first := river_vertices[index + corner]
				var second := river_vertices[index + (corner + 1) % 3]
				if _on_shore_edge(first, shared) and _on_shore_edge(second, shared):
					_append_bank_quad(mouths, first + drop_offset, second + drop_offset, level, false)
	for land: int in vertices_by_tile:
		var vertices: PackedVector3Array = vertices_by_tile[land]
		if vertices.is_empty():
			continue
		var surface := SurfaceTool.new()
		surface.begin(Mesh.PRIMITIVE_TRIANGLES)
		surface.set_smooth_group(-1)
		for vertex in vertices:
			surface.set_uv(_point_2d(vertex) * 0.8)
			surface.add_vertex(vertex)
		surface.generate_normals()
		var bank := MeshInstance3D.new()
		bank.mesh = surface.commit()
		bank.set_meta("land_tile", land)
		bank.material_override = _terrain_surface.get_child(land).material_override
		_shore_banks.add_child(bank)


func _on_shore_edge(vertex: Vector3, edge: PackedVector2Array) -> bool:
	var point := _point_2d(vertex)
	return point.distance_to(Geometry2D.get_closest_point_to_segment(point, edge[0], edge[1])) <= _diameter * 0.00005


func _append_bank_quad(output: PackedVector3Array, first: Vector3, second: Vector3, level: float,
		two_sided: bool = true) -> void:
	if (first.y - level) * (second.y - level) < 0.0:
		var crossing := first.lerp(second, (level - first.y) / (second.y - first.y))
		crossing.y = level
		_append_bank_quad(output, first, crossing, level, two_sided)
		_append_bank_quad(output, crossing, second, level, two_sided)
		return
	var lower_first := Vector3(first.x, level, first.z)
	var lower_second := Vector3(second.x, level, second.z)
	for triangle: Array in [[first, second, lower_second], [first, lower_second, lower_first]]:
		if (triangle[1] - triangle[0]).cross(triangle[2] - triangle[0]).length_squared() > 0.000000000001:
			# Both sides are visible depending on whether the bank is above or below water.
			output.append_array(PackedVector3Array(triangle))
			if two_sided:
				output.append_array(PackedVector3Array([triangle[2], triangle[1], triangle[0]]))


func _surface_mesh(vertices: PackedVector3Array) -> ArrayMesh:
	if vertices.is_empty():
		return null
	var surface := SurfaceTool.new()
	surface.begin(Mesh.PRIMITIVE_TRIANGLES)
	for vertex in vertices:
		surface.set_uv(_point_2d(vertex) * 0.8)
		surface.set_normal(Vector3.UP)
		surface.add_vertex(vertex)
	return surface.commit()


func _refresh_vegetation() -> void:
	_clear_children(_plants)
	if _fields.is_empty() or vegetation_density <= 0.0:
		return
	var rng := RandomNumberGenerator.new()
	for index in _meshes.size():
		var cover: int = _fields.land_cover[index]
		if cover == ClimateSettings.LAND_COVER_NONE:
			continue
		rng.seed = hash(_point_2d(_centers[index]).snapped(Vector2.ONE * 0.001))
		var forest_attempts := VEGETATION.forest_plant_attempts(cover)
		var attempts := roundi(maxi(forest_attempts, 1) * vegetation_density)
		for attempt in attempts:
			var asset := VEGETATION.choose_plant(cover, rng.randf())
			if asset != null:
				VEGETATION.place(_plants, _meshes[index], _diameter, _tiles[index][1], _tiles[index][0], asset, rng,
						0.22 if cover == ClimateSettings.LAND_COVER_TUNDRA else 0.0,
						0.42 if forest_attempts > 0 else 0.2, _is_dry_ground)


func _is_dry_ground(point: Vector3) -> bool:
	var clearance := _diameter * 0.07
	return _plant_exclusion == null or _plant_exclusion.distance_to(_point_2d(point), clearance) >= clearance


func _point_2d(point: Vector3) -> Vector2:
	return Vector2(point.x, point.z)


func _clear_children(parent: Node) -> void:
	for child in parent.get_children():
		parent.remove_child(child)
		child.queue_free()
