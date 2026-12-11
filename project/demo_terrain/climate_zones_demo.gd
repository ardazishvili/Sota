@tool
extends Node3D

const PALETTE = preload("res://addons/sota/climate_palette.gd")
const SurfaceProfile = preload("res://demo_terrain/climate_surface_profile.gd")
const SurfaceBlend = preload("res://demo_terrain/climate_surface_blend.gd")
const VEGETATION = preload("res://demo_terrain/terrain_vegetation.gd")
const MAX_PATCH_PLANTS := 16

@export var surface_profiles: Dictionary[int, SurfaceProfile] = {}:
	set(value):
		surface_profiles = value
		if is_node_ready():
			_queue_refresh()

## Show climate-driven snow cover. Local tundra patches use their own mask.
@export var show_snow_cover := true:
	set(value):
		show_snow_cover = value
		if is_node_ready():
			_queue_refresh()

## Optional continuous mask for patchy tundra snow.
@export var snow_patch_texture: Texture2D:
	set(value):
		snow_patch_texture = value
		if is_node_ready():
			_queue_refresh()

## Grow tundra-colored patches in nearby boreal forest using the snow patch mask.
@export var boreal_tundra_patches := false:
	set(value):
		boreal_tundra_patches = value
		if is_node_ready():
			_queue_refresh()

## Add ground-cover patches along desert and temperate forest transitions.
@export var temperate_transition_patches := false:
	set(value):
		temperate_transition_patches = value
		if is_node_ready():
			_queue_refresh()

## Add sand and canopy patches at savanna transitions.
@export var hot_transition_patches := false:
	set(value):
		hot_transition_patches = value
		if is_node_ready():
			_queue_refresh()

## Width of the transition on each side, as a fraction of the tile diameter.
@export_range(0.0, 0.25, 0.01) var surface_blend_width := 0.20:
	set(value):
		surface_blend_width = value
		if is_node_ready():
			_queue_refresh()

## Maximum visual distortion as a fraction of the tile diameter.
@export_range(0.0, 0.20, 0.01) var surface_distortion := 0.12:
	set(value):
		surface_distortion = value
		if is_node_ready():
			_queue_refresh()

## Maximum dune height as a fraction of the tile diameter.
@export_range(0.0, 0.30, 0.01) var dune_height := 0.16:
	set(value):
		dune_height = value
		_update_relief()

## Maximum tundra relief as a fraction of the tile diameter.
@export_range(0.0, 0.30, 0.01) var tundra_height := 0.07:
	set(value):
		tundra_height = value
		_update_relief()

## Horizontal clearance between tundra plants and high ground, in tile diameters.
@export_range(0.0, 0.4, 0.01) var tundra_peak_clearance := 0.22:
	set(value):
		tundra_peak_clearance = value
		if is_node_ready():
			_queue_refresh()

## Wind direction in degrees, measured from positive X toward positive Z.
@export_range(0.0, 360.0, 1.0) var dune_direction_degrees := 30.0:
	set(value):
		dune_direction_degrees = value
		_update_relief()

## Continue dune crests across adjacent desert tiles.
@export var continuous_dunes := false:
	set(value):
		continuous_dunes = value
		_update_relief()

@onready var _terrain: HexagonalRidgeHexGrid = $Terrain
var _refresh_pending := false


func _ready() -> void:
	_terrain.climate_overlay_changed.connect(_queue_refresh)
	_update_relief()
	_queue_refresh()


func _update_relief() -> void:
	if is_node_ready():
		_terrain.set_climate_relief(dune_height, tundra_height, dune_direction_degrees, continuous_dunes)


func _queue_refresh() -> void:
	if not _refresh_pending:
		_refresh_pending = true
		_refresh.call_deferred()


func _refresh() -> void:
	_refresh_pending = false
	if not is_inside_tree():
		return

	var layer := VEGETATION.reset_layer(_terrain)
	var tiles := _terrain.get_biome_preview_tiles()
	var overlay := _terrain.get_climate_overlay()
	var meshes := _terrain.get_hex_meshes()
	var ground_detail := _terrain.get_plain_texture()
	var diameter := _terrain.get_diameter()
	var rng := RandomNumberGenerator.new()
	var patch_plants := PackedVector4Array()
	var use_patch_plants := temperate_transition_patches or hot_transition_patches
	var blend: SurfaceBlend
	if surface_blend_width > 0.0 and not overlay.is_empty():
		blend = SurfaceBlend.new(surface_profiles, tiles, overlay, surface_blend_width, diameter, hot_transition_patches)
	for i in meshes.size():
		var mesh: SotaMesh = meshes[i]
		var material := mesh.material as ShaderMaterial
		var cover: int = ClimateSettings.LAND_COVER_NONE if overlay.is_empty() else overlay[i].land_cover
		if material != null:
			# Snow and fallback surfaces need the same detail across elevation biomes.
			material.set_shader_parameter("plain_texture", ground_detail)
			material.set_shader_parameter("show_snow_cover", show_snow_cover)
			material.set_shader_parameter("use_snow_patches",
					snow_patch_texture != null and (blend != null or cover == ClimateSettings.LAND_COVER_TUNDRA))
			material.set_shader_parameter("snow_patch_texture", snow_patch_texture)
			material.set_shader_parameter("use_boreal_tundra_patches",
					boreal_tundra_patches and snow_patch_texture != null)
			material.set_shader_parameter("use_temperate_transition_patches", temperate_transition_patches)
			material.set_shader_parameter("use_hot_transition_patches", hot_transition_patches)
			material.set_shader_parameter("ground_warp", Vector2(surface_distortion * diameter, 1.0 / diameter))
			if blend != null and tiles[i][0] != SurfaceBlend.WATER_BIOME:
				blend.apply(material, i)
			else:
				material.set_shader_parameter("land_blend_outer_radius", 0.0)
		if overlay.is_empty():
			if material != null:
				material.set_shader_parameter("land_cover_color", PALETTE.COLORS[ClimateSettings.LAND_COVER_GRASSLAND])
				material.set_shader_parameter("snow_covered", false)
				_apply_surface(material, null)
			continue

		var snowy: bool = show_snow_cover and overlay[i].snow_covered
		if material != null:
			var surface_cover := ClimateSettings.LAND_COVER_DESERT if cover == ClimateSettings.LAND_COVER_NONE else cover
			material.set_shader_parameter("land_cover_color", PALETTE.COLORS[surface_cover])
			material.set_shader_parameter("snow_color", PALETTE.SNOW_COLORS[2])
			material.set_shader_parameter("snow_covered", snowy)
			_apply_surface(material, surface_profiles.get(cover))
		var center := mesh.get_aabb().get_center()
		# Use a position-based seed so resizing the grid keeps existing plants in place.
		rng.seed = hash(Vector2(center.x, center.z).snapped(Vector2.ONE * 0.001))
		var plant := _choose_plant(cover, snowy, rng.randf())
		if plant != null:
			var clearance := tundra_peak_clearance if cover == ClimateSettings.LAND_COVER_TUNDRA else 0.0
			var plant_count := layer.get_child_count()
			VEGETATION.place(layer, mesh, diameter, tiles[i][1], tiles[i][0], plant, rng, clearance)
			if use_patch_plants and layer.get_child_count() > plant_count:
				var placed := layer.get_child(plant_count) as Node3D
				var canopy := 0.0
				if plant == VEGETATION.PALM:
					canopy = 2.0
				elif plant == VEGETATION.BROADLEAF or plant == VEGETATION.SPRUCE:
					canopy = 1.0
				patch_plants.append(Vector4(placed.position.x, placed.position.z, canopy, placed.rotation.y))

	if use_patch_plants and blend != null:
		_apply_patch_plants(meshes, patch_plants, diameter)


func _apply_patch_plants(meshes: Array, plants: PackedVector4Array, diameter: float) -> void:
	for mesh: SotaMesh in meshes:
		var material := mesh.material as ShaderMaterial
		if material == null:
			continue
		var center := mesh.get_aabb().get_center()
		var nearby := PackedVector4Array()
		for plant in plants:
			if Vector2(plant.x, plant.y).distance_squared_to(Vector2(center.x, center.z)) < diameter * diameter * 2.56:
				nearby.append(plant)
		var count := mini(nearby.size(), MAX_PATCH_PLANTS)
		nearby.resize(MAX_PATCH_PLANTS)
		material.set_shader_parameter("patch_plant_count", count)
		material.set_shader_parameter("patch_plants", nearby)


func _apply_surface(material: ShaderMaterial, profile: SurfaceProfile) -> void:
	var has_texture := profile != null and profile.ground_texture != null
	material.set_shader_parameter("use_ground_texture", has_texture)
	if has_texture:
		material.set_shader_parameter("ground_texture", profile.ground_texture)
		material.set_shader_parameter("ground_texture_scale", profile.texture_scale)
		material.set_shader_parameter("ground_texture_tint", profile.tint)
		material.set_shader_parameter("ground_texture_mipmap_bias", profile.texture_mipmap_bias)
		material.set_shader_parameter("ground_palette_blend", profile.palette_blend)


func _choose_plant(cover: int, snowy: bool, roll: float) -> PackedScene:
	if snowy:
		if cover == ClimateSettings.LAND_COVER_BOREAL_FOREST and roll < 0.45:
			return VEGETATION.SPRUCE
		return null

	match cover:
		ClimateSettings.LAND_COVER_BOREAL_FOREST:
			if roll < 0.43:
				return VEGETATION.SPRUCE
			if roll < 0.68:
				return VEGETATION.SHRUB
		ClimateSettings.LAND_COVER_TEMPERATE_FOREST:
			if roll < 0.32:
				return VEGETATION.BROADLEAF
			if roll < 0.48:
				return VEGETATION.SPRUCE
			if roll < 0.58:
				return VEGETATION.SHRUB
		ClimateSettings.LAND_COVER_TROPICAL_FOREST:
			if roll < 0.55:
				return VEGETATION.PALM
			if roll < 0.75:
				return VEGETATION.GRASS
		ClimateSettings.LAND_COVER_SAVANNA:
			if roll < 0.18:
				return VEGETATION.ACACIA
			if roll < 0.42:
				return VEGETATION.GRASS
		ClimateSettings.LAND_COVER_GRASSLAND:
			if roll < 0.38:
				return VEGETATION.GRASS
			if roll < 0.48:
				return VEGETATION.SHRUB
		ClimateSettings.LAND_COVER_TUNDRA:
			if roll < 0.20:
				return VEGETATION.SHRUB
		ClimateSettings.LAND_COVER_DESERT:
			if roll < 0.08:
				return VEGETATION.CACTUS
	return null
