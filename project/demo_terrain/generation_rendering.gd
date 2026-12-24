@tool
extends Node3D

const CLIMATE = preload("res://addons/sota/climate_palette.gd")
const VISUALS = preload("res://demo_terrain/climate_terrain_visuals.gd")
const SurfaceProfile = preload("res://demo_terrain/climate_surface_profile.gd")
const SurfaceBlend = preload("res://demo_terrain/climate_surface_blend.gd")
const VEGETATION = preload("res://demo_terrain/terrain_vegetation.gd")
const SHADER = preload("res://demo_terrain/shaders/climate_terrain.gdshader")
const GRASS_TEXTURE = preload("res://demo_terrain/textures/yellow_grass.png")
const SNOW_PATCH_TEXTURE = preload("res://demo_terrain/resources/climate_surfaces/tundra_snow_patches.tres")

@export var surface_profiles: Dictionary[int, SurfaceProfile] = VISUALS.DEFAULT_SURFACE_PROFILES.duplicate():
	set(value):
		surface_profiles = value
		if is_node_ready():
			_connect_surface_profiles()
			_surface_profile_changed()

var _land_cover := PackedInt32Array()
var _surface_attributes := {}
var _tile_ids := PackedInt32Array()
var _tile_indices := {}
var _connected_profiles: Array[SurfaceProfile] = []
var _tiles: Array = []
var _diameter := 1.0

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
	if not _tile_ids.is_empty():
		_refresh_materials()


func render_final(grid: HexagonalRidgeHexGrid, geometry: Dictionary, climate_fields: Dictionary) -> void:
	_tile_ids = geometry.get("tile_ids", PackedInt32Array())
	_surface_attributes = geometry.get("surface_attributes_by_id", {})
	_land_cover = climate_fields.get("land_cover", PackedInt32Array()) if not geometry.is_empty() else PackedInt32Array()
	_tiles = grid.get_biome_preview_tiles(true) if not geometry.is_empty() else []
	_diameter = grid.get_diameter()
	_tile_indices.clear()
	for index in _tiles.size():
		_tile_indices[_tile_ids[index]] = index
	_clear_children(_terrain_surface)
	_clear_children(_shore_banks)
	var source_meshes := grid.get_hex_meshes()
	if not geometry.is_empty():
		for index in _tile_ids.size():
			var id: int = _tile_ids[index]
			var instance := MeshInstance3D.new()
			# Preserve the existing native material/normal/UV resources on unchanged tiles.
			instance.mesh = source_meshes[index]
			if geometry.relief_tile_ids.has(id):
				var surface := SurfaceTool.new()
				surface.begin(Mesh.PRIMITIVE_TRIANGLES)
				for vertex: Vector3 in geometry.final_vertices[id]:
					surface.add_vertex(vertex)
				surface.generate_normals()
				instance.mesh = surface.commit()
			instance.visible = not geometry.water_tile_ids.has(id)
			_terrain_surface.add_child(instance)
	_refresh_materials()
	_refresh_water(geometry)
	_refresh_vegetation(geometry)


func _refresh_materials() -> void:
	var blend: SurfaceBlend
	if not _surface_attributes.is_empty():
		var classified_tiles := _tiles.duplicate(true)
		# Submerged tiles also contribute their substrate to material blending.
		for tile in classified_tiles:
			if tile[0] == VEGETATION.Biome.WATER:
				tile[0] = VEGETATION.Biome.PLAIN
		blend = SurfaceBlend.new(surface_profiles, classified_tiles, [], 0.0, _diameter, false,
				_surface_attributes, _tile_ids)
	for index in _terrain_surface.get_child_count():
		var instance := _terrain_surface.get_child(index) as MeshInstance3D
		var tile_attributes: Dictionary = _surface_attributes.get(_tile_ids[index], {})
		var fallback_cover: int = _land_cover[index] if not _land_cover.is_empty() else ClimateSettings.LAND_COVER_GRASSLAND
		if fallback_cover == ClimateSettings.LAND_COVER_NONE:
			fallback_cover = ClimateSettings.LAND_COVER_GRASSLAND
		var cover: int = tile_attributes.get("surface_cover", fallback_cover)
		var material := ShaderMaterial.new()
		material.shader = SHADER
		material.set_shader_parameter("plain_texture", GRASS_TEXTURE)
		material.set_shader_parameter("water_override", 0)
		material.set_shader_parameter("ground_warp", Vector2(0.08 * _diameter, 1.0 / _diameter))
		material.set_shader_parameter("land_cover_color", CLIMATE.COLORS[cover])
		VISUALS.apply_surface(material, surface_profiles.get(cover))
		if blend != null:
			blend.apply(material, index)
		if tile_attributes.get("snow_coverage", false):
			material.set_shader_parameter("snow_patch_texture", SNOW_PATCH_TEXTURE)
			material.set_shader_parameter("use_snow_patches", true)
			if tile_attributes.has("mountain_snowline"):
				material.set_shader_parameter("mountain_snowline", tile_attributes.mountain_snowline)
		instance.material_override = material
	for bank in _shore_banks.get_children():
		bank.material_override = _terrain_surface.get_child(_tile_indices[bank.get_meta("land_tile")]).material_override


func _refresh_water(geometry: Dictionary) -> void:
	_water_surface.mesh = null
	_marsh_surface.mesh = null
	_river_surface.mesh = null
	_river_mouths.mesh = null
	_clear_children(_shore_banks)
	if geometry.is_empty():
		return
	var water: PackedVector3Array = geometry.water_vertices
	_water_surface.mesh = _surface_mesh(water)
	_marsh_surface.mesh = _surface_mesh(geometry.marsh_vertices)
	_river_surface.mesh = _surface_mesh(geometry.river_vertices)
	_river_mouths.mesh = _surface_mesh(geometry.river_mouth_vertices)
	for land_id: int in geometry.shore_banks_by_id:
		var vertices: PackedVector3Array = geometry.shore_banks_by_id[land_id]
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
		bank.set_meta("land_tile", land_id)
		bank.material_override = _terrain_surface.get_child(_tile_indices[land_id]).material_override
		_shore_banks.add_child(bank)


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


func _refresh_vegetation(geometry: Dictionary) -> void:
	_clear_children(_plants)
	for entry: Dictionary in geometry.get("vegetation_instances", []):
		var asset: PackedScene = VEGETATION.ASSETS.get(entry.asset_id)
		if asset == null:
			continue
		var plant := asset.instantiate() as Node3D
		plant.position = entry.position
		plant.rotation = entry.rotation
		plant.scale = entry.scale
		_plants.add_child(plant)


func _point_2d(point: Vector3) -> Vector2:
	return Vector2(point.x, point.z)


func _clear_children(parent: Node) -> void:
	for child in parent.get_children():
		parent.remove_child(child)
		child.queue_free()
