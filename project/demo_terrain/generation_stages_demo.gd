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
const CLIMATE = preload("res://addons/sota/climate_palette.gd")
const WaterFootprint = preload("res://demo_terrain/generation_water_footprint.gd")
const SurfaceProfile = preload("res://demo_terrain/climate_surface_profile.gd")
const TEMPERATURE_SCRIPT = preload("res://demo_terrain/generation_temperature.gd")

@export_tool_button("Print Pass Traces") var print_pass_traces = _print_pass_traces


func _print_pass_traces() -> void:
	if not is_node_ready():
		return
	for grid in get_base_terrain_grids():
		print(grid.name)
		for entry: Dictionary in grid.get_terrain_execution_trace():
			print("  %s: %s (%.3f ms)" % [entry["pass"], entry.status, entry.milliseconds])


# These Inspector properties proxy the stored native grid properties. Editing
# one records a normal Inspector action and applies the same value to every stage.
@export_group("1. Base Terrain")
@export_subgroup("Grid geometry")
@export_custom(PROPERTY_HINT_RANGE, "1,12,1,or_greater", PROPERTY_USAGE_EDITOR) var grid_size: int:
	get:
		return _base_value(&"_size", 4)
	set(value):
		_set_base_value(&"_size", maxi(value, 1))
@export_custom(PROPERTY_HINT_RANGE, "0.1,10.0,0.1,or_greater", PROPERTY_USAGE_EDITOR) var tile_diameter: float:
	get:
		return _base_value(&"_diameter", 1.0)
	set(value):
		_set_base_value(&"_diameter", maxf(value, 0.1))
@export_custom(PROPERTY_HINT_RANGE, "1,12,1,or_greater", PROPERTY_USAGE_EDITOR) var divisions: int:
	get:
		return _base_value(&"_divisions", 6)
	set(value):
		_set_base_value(&"_divisions", maxi(value, 1))
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var excluded_tile_ids: PackedInt32Array:
	get:
		return _base_value(&"excluded_tile_ids", PackedInt32Array())
	set(value):
		_set_base_value(&"excluded_tile_ids", value)

@export_subgroup("Elevation biomes")
@export_custom(PROPERTY_HINT_RESOURCE_TYPE, "BiomeSettings", PROPERTY_USAGE_EDITOR) var biome_settings: BiomeSettings:
	get:
		return _base_value(&"biome_settings", null)
	set(value):
		_set_base_value(&"biome_settings", value)

@export_subgroup("Biome noise")
@export_custom(PROPERTY_HINT_RESOURCE_TYPE, "FastNoiseLite", PROPERTY_USAGE_EDITOR) var biome_noise: FastNoiseLite:
	get:
		return _base_value(&"noise_biomes", null)
	set(value):
		_set_base_value(&"noise_biomes", value)

@export_subgroup("Plain and hill relief")
@export_custom(PROPERTY_HINT_RANGE, "0,2,0.01,or_greater", PROPERTY_USAGE_EDITOR) var plain_hill_gain: float:
	get:
		return _base_value(&"biomes_plain_hill_gain", 0.22)
	set(value):
		_set_base_value(&"biomes_plain_hill_gain", maxf(value, 0.0))
@export_custom(PROPERTY_HINT_RESOURCE_TYPE, "FastNoiseLite", PROPERTY_USAGE_EDITOR) var plain_hill_noise: FastNoiseLite:
	get:
		return _base_value(&"noise_plain_hill", null)
	set(value):
		_set_base_value(&"noise_plain_hill", value)

@export_subgroup("Mountain and water ridges")
@export_custom(PROPERTY_HINT_RANGE, "0,4,0.05,or_greater", PROPERTY_USAGE_EDITOR) var ridge_top_offset: float:
	get:
		return _base_value(&"ridge_top_offset", 0.85)
	set(value):
		_set_base_value(&"ridge_top_offset", maxf(value, 0.0))
@export_custom(PROPERTY_HINT_RANGE, "-4,0,0.025,or_less", PROPERTY_USAGE_EDITOR) var ridge_bottom_offset: float:
	get:
		return _base_value(&"ridge_bottom_offset", -0.15)
	set(value):
		_set_base_value(&"ridge_bottom_offset", minf(value, 0.0))
@export_custom(PROPERTY_HINT_RANGE, "0,1,0.01,or_greater", PROPERTY_USAGE_EDITOR) var ridge_variation_min: float:
	get:
		return _base_value(&"ridge_variation_min_bound", 0.0)
	set(value):
		_set_base_value(&"ridge_variation_min_bound", clampf(value, 0.0, ridge_variation_max))
@export_custom(PROPERTY_HINT_RANGE, "0,1,0.01,or_greater", PROPERTY_USAGE_EDITOR) var ridge_variation_max: float:
	get:
		return _base_value(&"ridge_variation_max_bound", 0.1)
	set(value):
		_set_base_value(&"ridge_variation_max_bound", maxf(value, ridge_variation_min))
@export_custom(PROPERTY_HINT_RESOURCE_TYPE, "FastNoiseLite", PROPERTY_USAGE_EDITOR) var ridge_noise: FastNoiseLite:
	get:
		return _base_value(&"noise_mountain_water", null)
	set(value):
		_set_base_value(&"noise_mountain_water", value)

@export_group("2. Initial Water Bodies")
@export_custom(PROPERTY_HINT_MULTILINE_TEXT, "", PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY) var water_body_inputs: String:
	get:
		return "Stage 1 water cutoff, grid layout and topology."

@export_group("3. Temperature Field")
## Shared with atmospheric moisture in stage 4.
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var climate_seed: int:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"seed", 155)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"seed", value)
@export_custom(PROPERTY_HINT_RANGE, "0.001,2,0.001,or_greater", PROPERTY_USAGE_EDITOR) var temperature_frequency: float:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"temperature_frequency", 0.22)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"temperature_frequency", value)
@export_custom(PROPERTY_HINT_RANGE, "0,2,0.01,or_greater", PROPERTY_USAGE_EDITOR) var elevation_cooling: float:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"elevation_cooling", 0.4)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"elevation_cooling", value)

@export_group("4. Atmospheric Moisture and Precipitation")
@export_custom(PROPERTY_HINT_RANGE, "0.001,2,0.001,or_greater", PROPERTY_USAGE_EDITOR) var moisture_frequency: float:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"moisture_frequency", 0.25)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"moisture_frequency", value)

@export_group("5. Drainage and Runoff")
@export_custom(PROPERTY_HINT_MULTILINE_TEXT, "", PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY) var drainage_inputs: String:
	get:
		return "Stage 1 elevations, stage 2 water outlets and stage 4 precipitation."

@export_group("6. Lakes and Terminal Basins")
@export_custom(PROPERTY_HINT_RANGE, "0,12,0.05,or_greater", PROPERTY_USAGE_EDITOR) var marsh_runoff_threshold: float:
	get:
		return _stage_value(_stage_resource("BasinTerrain", &"basin_settings"), &"marsh_runoff_threshold", 0.35)
	set(value):
		_set_stage_value(_stage_resource("BasinTerrain", &"basin_settings"), &"marsh_runoff_threshold", value)
@export_custom(PROPERTY_HINT_RANGE, "0,12,0.05,or_greater", PROPERTY_USAGE_EDITOR) var lake_runoff_threshold: float:
	get:
		return _stage_value(_stage_resource("BasinTerrain", &"basin_settings"), &"lake_runoff_threshold", 5.0)
	set(value):
		_set_stage_value(_stage_resource("BasinTerrain", &"basin_settings"), &"lake_runoff_threshold", value)

@export_group("7. River Channel Selection")
@export_custom(PROPERTY_HINT_RANGE, "0.05,12,0.05,or_greater", PROPERTY_USAGE_EDITOR) var river_runoff_threshold: float:
	get:
		return _stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"runoff_threshold", 1.0)
	set(value):
		_set_stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"runoff_threshold", value)
@export_custom(PROPERTY_HINT_RANGE, "0.25,4,0.05", PROPERTY_USAGE_EDITOR) var river_density: float:
	get:
		return _stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"density", 1.0)
	set(value):
		_set_stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"density", value)
@export_custom(PROPERTY_HINT_RANGE, "0.25,4,0.05", PROPERTY_USAGE_EDITOR) var river_length: float:
	get:
		return _stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"length", 1.0)
	set(value):
		_set_stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"length", value)
## Also controls the protected river corridors and final river meshes in stages 10 and 11.
@export_custom(PROPERTY_HINT_RANGE, "0.5,4,0.1", PROPERTY_USAGE_EDITOR) var river_width_scale: float:
	get:
		return _stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"width_scale", 0.8)
	set(value):
		_set_stage_value(_stage_resource("ChannelTerrain", &"channel_settings"), &"width_scale", value)

@export_group("8. Local Moisture")
@export_custom(PROPERTY_HINT_RANGE, "0,1,0.01", PROPERTY_USAGE_EDITOR) var river_moisture_boost: float:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"river_moisture_boost", 0.2)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"river_moisture_boost", value)
@export_custom(PROPERTY_HINT_RANGE, "0,1,0.01", PROPERTY_USAGE_EDITOR) var shore_moisture_boost: float:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"shore_moisture_boost", 0.16)
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"shore_moisture_boost", value)

@export_group("9. Climate and Land Cover")
## X is the cold cutoff, Y is the hot cutoff. Both must be in [0, 1], in increasing order.
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var temperature_cutoffs: Vector2:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"temperature_cutoffs", Vector2(0.25, 0.75))
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"temperature_cutoffs", value)
## X is the dry cutoff, Y is the wet cutoff. Both must be in [0, 1], in increasing order.
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var moisture_cutoffs: Vector2:
	get:
		return _stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"moisture_cutoffs", Vector2(0.68, 0.85))
	set(value):
		_set_stage_value(_stage_resource("TemperatureTerrain", &"climate_settings"), &"moisture_cutoffs", value)

@export_group("10. Climate Relief")
@export_custom(PROPERTY_HINT_RANGE, "0,0.3,0.01", PROPERTY_USAGE_EDITOR) var dune_height: float:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"dune_height", 0.25)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"dune_height", value)
@export_custom(PROPERTY_HINT_RANGE, "0,0.3,0.01", PROPERTY_USAGE_EDITOR) var tundra_height: float:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"tundra_height", 0.20)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"tundra_height", value)
@export_custom(PROPERTY_HINT_RANGE, "0,360,1", PROPERTY_USAGE_EDITOR) var dune_direction_degrees: float:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"dune_direction_degrees", 35.0)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"dune_direction_degrees", value)
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var hex_edge_rivers: bool:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"hex_edge_rivers", true)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"hex_edge_rivers", value)

@export_group("11. Rendering and Vegetation")
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var render_rivers: bool:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"render_rivers", true)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"render_rivers", value)
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var shore_banks_enabled: bool:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"shore_banks_enabled", true)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"shore_banks_enabled", value)
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var climate_surface_enabled: bool:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"climate_surface_enabled", true)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"climate_surface_enabled", value)
@export_custom(PROPERTY_HINT_RANGE, "0,1,0.01,or_greater", PROPERTY_USAGE_EDITOR) var surface_blend_width: float:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"surface_blend_width", 0.16)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"surface_blend_width", value)
@export_custom(PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR) var vegetation_enabled: bool:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"vegetation_enabled", true)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"vegetation_enabled", value)
@export_custom(PROPERTY_HINT_RANGE, "0,3,0.1", PROPERTY_USAGE_EDITOR) var vegetation_density: float:
	get:
		return _stage_value(get_node_or_null("ClimateReliefTerrain"), &"vegetation_density", 1.0)
	set(value):
		_set_stage_value(get_node_or_null("ClimateReliefTerrain"), &"vegetation_density", value)
@export_custom(PROPERTY_HINT_TYPE_STRING, "%d:;%d/%d:Resource" % [TYPE_INT, TYPE_OBJECT, PROPERTY_HINT_RESOURCE_TYPE], PROPERTY_USAGE_EDITOR) var surface_profiles: Dictionary[int, SurfaceProfile]:
	get:
		var empty: Dictionary[int, SurfaceProfile] = {}
		return _stage_value(get_node_or_null("RenderingTerrain"), &"surface_profiles", empty)
	set(value):
		_set_stage_value(get_node_or_null("RenderingTerrain"), &"surface_profiles", value)
@export_group("")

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
@onready var _generated_marshes: MeshInstance3D = $GeneratedMarshes
@onready var _overflow_paths: MeshInstance3D = $OverflowPaths
@onready var _channel_terrain: HexagonalRidgeHexGrid = $ChannelTerrain
@onready var _channel_shorelines: MeshInstance3D = $ChannelShorelines
@onready var _channel_arrows: MeshInstance3D = $ChannelArrows
@onready var _channel_marshes: MeshInstance3D = $ChannelMarshes
@onready var _channel_overflow: MeshInstance3D = $ChannelOverflow
@onready var _river_channels: MeshInstance3D = $RiverChannels
@onready var _local_terrain: HexagonalRidgeHexGrid = $LocalMoistureTerrain
@onready var _local_shorelines: MeshInstance3D = $LocalMoistureShorelines
@onready var _local_marshes: MeshInstance3D = $LocalMoistureMarshes
@onready var _local_overflow: MeshInstance3D = $LocalMoistureOverflow
@onready var _local_channels: MeshInstance3D = $LocalMoistureChannels

@onready var _land_cover_terrain: HexagonalRidgeHexGrid = $LandCoverTerrain
@onready var _land_cover_shorelines: MeshInstance3D = $LandCoverShorelines
@onready var _land_cover_marshes: MeshInstance3D = $LandCoverMarshes
@onready var _land_cover_overflow: MeshInstance3D = $LandCoverOverflow
@onready var _land_cover_channels: MeshInstance3D = $LandCoverChannels

@onready var _relief_terrain: HexagonalRidgeHexGrid = $ClimateReliefTerrain
@onready var _relief_surface: Node3D = $ClimateReliefSurface
@onready var _relief_shorelines: MeshInstance3D = $ClimateReliefShorelines
@onready var _relief_marshes: MeshInstance3D = $ClimateReliefMarshes
@onready var _relief_overflow: MeshInstance3D = $ClimateReliefOverflow
@onready var _relief_channels: MeshInstance3D = $ClimateReliefChannels
@onready var _rendering_terrain: Node3D = $RenderingTerrain

var temperature_field := PackedFloat32Array()
var atmospheric_moisture_field := PackedFloat32Array()
var precipitation_field := PackedFloat32Array()
var drainage_fields := {}
var basin_fields := {}
var river_fields := {}
var local_moisture_fields := {}
var land_cover_fields := {}
var climate_relief_fields := {}
var _layout_size := -1
var _layout_diameter := -1.0
var _layout_excluded_ids := PackedInt32Array()
var _layout_pending := false

# Stage centers at the demo's default size (4) and diameter (1).
const STAGE_CENTERS := [
	Vector3(-13.2, 0, 0), Vector3(-4.4, 0, 0), Vector3(4.4, 0, 0), Vector3(13.2, 0, 0),
	Vector3(13.2, 0, 10.8), Vector3(4.4, 0, 10.8), Vector3(-4.4, 0, 10.8), Vector3(-13.2, 0, 10.8),
	Vector3(-13.2, 0, 21.6), Vector3(-4.4, 0, 21.6), Vector3(4.4, 0, 21.6),
]


func _ready() -> void:
	_base_terrain.biome_preview_changed.connect(_refresh_base_terrain_colors)
	_base_terrain.biome_preview_changed.connect(_queue_layout)
	_initial_water_bodies.biome_preview_changed.connect(_refresh_water_bodies)
	_temperature_terrain.climate_overlay_changed.connect(_refresh_temperature_field)
	_atmosphere_terrain.climate_overlay_changed.connect(_refresh_atmosphere)
	_drainage_terrain.climate_overlay_changed.connect(_refresh_drainage)
	_basin_terrain.climate_overlay_changed.connect(_refresh_basins)
	_channel_terrain.climate_overlay_changed.connect(_refresh_channels)
	_channel_terrain.biome_preview_changed.connect(_refresh_channels)
	_local_terrain.climate_overlay_changed.connect(_refresh_local_moisture)
	_local_terrain.biome_preview_changed.connect(_refresh_local_moisture)
	_land_cover_terrain.climate_overlay_changed.connect(_refresh_land_cover)
	_land_cover_terrain.biome_preview_changed.connect(_refresh_land_cover)
	_relief_terrain.climate_overlay_changed.connect(_refresh_climate_relief)
	_relief_terrain.biome_preview_changed.connect(_refresh_climate_relief)
	_relief_terrain.render_geometry_changed.connect(_refresh_final_rendering)
	_refresh_base_terrain_colors()
	_refresh_water_bodies()
	_refresh_temperature_field()
	_refresh_atmosphere()
	_refresh_drainage()
	_refresh_basins()
	_refresh_channels()
	_refresh_local_moisture()
	_refresh_land_cover()
	_refresh_climate_relief()
	_refresh_final_rendering()
	_create_land_cover_legend()
	_update_layout()


# Stages 10 and 11 share one native grid and executor.
func get_base_terrain_grids() -> Array[HexagonalRidgeHexGrid]:
	return [_base_terrain, _initial_water_bodies, _temperature_terrain, _atmosphere_terrain,
			_drainage_terrain, _basin_terrain, _channel_terrain, _local_terrain,
			_land_cover_terrain, _relief_terrain]


func _base_value(property: StringName, fallback: Variant) -> Variant:
	var base := get_node_or_null("BaseTerrain") as HexagonalRidgeHexGrid
	return base.get(property) if is_instance_valid(base) else fallback


func _set_base_value(property: StringName, value: Variant) -> void:
	if not is_node_ready():
		return
	for grid in get_base_terrain_grids():
		if grid.get(property) != value:
			grid.set(property, value)


func _stage_resource(node_name: String, property: StringName) -> Resource:
	var node := get_node_or_null(NodePath(node_name))
	return node.get(property) if is_instance_valid(node) else null


func _stage_value(target: Object, property: StringName, fallback: Variant) -> Variant:
	return target.get(property) if is_instance_valid(target) else fallback


func _set_stage_value(target: Object, property: StringName, value: Variant) -> void:
	if is_node_ready() and is_instance_valid(target) and target.get(property) != value:
		target.set(property, value)


func _queue_layout() -> void:
	if _layout_pending or (_layout_size == _base_terrain.get_size() \
			and is_equal_approx(_layout_diameter, _base_terrain.get_diameter()) \
			and _layout_excluded_ids == _base_terrain.get_excluded_tile_ids()):
		return
	_layout_pending = true
	_update_layout.call_deferred()


func _update_layout() -> void:
	_layout_pending = false
	var tiles := _base_terrain.get_biome_preview_tiles()
	if tiles.is_empty():
		return
	_layout_size = _base_terrain.get_size()
	_layout_diameter = _base_terrain.get_diameter()
	_layout_excluded_ids = _base_terrain.get_excluded_tile_ids()
	var bounds := AABB(tiles[0][1][0], Vector3.ZERO)
	for tile: Array in tiles:
		for corner: Vector3 in tile[1]:
			bounds = bounds.expand(corner)
	var center := bounds.get_center()
	center.y = 0.0
	var factor := maxf(bounds.size.x / (9.0 * sqrt(3.0) * 0.5), bounds.size.z / 7.0)
	var grids := get_base_terrain_grids()
	var overlays := [[], [_shorelines], [_temperature_shorelines], [_atmosphere_shorelines],
			[_drainage_shorelines, _drainage_arrows], [_basin_shorelines, _basin_arrows, _generated_marshes, _overflow_paths],
			[_channel_shorelines, _channel_arrows, _channel_marshes, _channel_overflow, _river_channels],
			[_local_shorelines, _local_marshes, _local_overflow, _local_channels],
			[_land_cover_shorelines, _land_cover_marshes, _land_cover_overflow, _land_cover_channels],
			[_relief_shorelines, _relief_marshes, _relief_overflow, _relief_channels, _relief_surface]]
	for index in grids.size():
		grids[index].position = STAGE_CENTERS[index] * factor - center
		for overlay: Node3D in overlays[index]:
			overlay.position = grids[index].position
	_rendering_terrain.position = STAGE_CENTERS[-1] * factor - center
	$StageLabels.scale = Vector3.ONE * factor
	$Camera3D.position = Vector3(0, 29, 26.9) * factor
	$Camera3D.size = 56.0 * factor


func _create_land_cover_legend() -> void:
	for index in range(1, CLIMATE.NAMES.size()):
		var label := Label3D.new()
		label.text = CLIMATE.NAMES[index]
		label.modulate = CLIMATE.COLORS[index]
		label.font_size = 29
		label.outline_size = 0
		label.pixel_size = 0.012
		label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		label.position = Vector3(float((index - 1) % 3 - 1) * 2.4, 0.0,
				floorf(float(index - 1) / 3.0) * 0.65)
		$StageLabels/LandCoverLegend.add_child(label)


func _refresh_base_terrain_colors() -> void:
	_apply_biome_colors(_base_terrain)


func _apply_biome_colors(grid: HexagonalRidgeHexGrid) -> void:
	var tiles := grid.get_biome_preview_tiles(true)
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
		for overlay in [_basin_arrows, _generated_marshes, _overflow_paths]:
			overlay.mesh = null
		return
	var excluded := _apply_basin_colors(_basin_terrain, _basin_shorelines, basin_fields)
	_draw_drainage_arrows(_basin_terrain, _basin_arrows, basin_fields.drainage, excluded, _water_footprint(basin_fields, _basin_terrain.get_diameter()))
	_set_basin_surface(_basin_terrain, _generated_marshes, basin_fields.marsh_vertices)
	_draw_overflow_paths(_basin_terrain, _overflow_paths, basin_fields)


func _apply_basin_colors(grid: HexagonalRidgeHexGrid, shoreline_overlay: MeshInstance3D,
		fields: Dictionary, scalar_field: PackedFloat32Array = PackedFloat32Array(),
		palette: Array = RUNOFF_COLORS) -> PackedInt32Array:
	# The basin and initial water classifications both occupy whole hexagonal tiles.
	_apply_water_colors(grid, shoreline_overlay, fields.water_features)
	_apply_scalar_colors(grid, fields.drainage.normalized_runoff if scalar_field.is_empty() else scalar_field, palette)
	var meshes := grid.get_hex_meshes()
	var excluded := PackedInt32Array()
	for basin: Dictionary in fields.water_features.basins:
		var color := MARSH_COLOR if basin.marsh else GENERATED_LAKE_COLOR
		for index: int in basin.tiles:
			var material := meshes[index].material as ShaderMaterial
			material.set_shader_parameter("biome_color", color)
		excluded.append_array(basin.tiles)
		var path: PackedInt32Array = basin.overflow
		for index in range(path.size() - 1):
			excluded.append(path[index])
	return excluded


func _refresh_channels() -> void:
	river_fields = _channel_terrain.call("get_river_fields")
	if river_fields.is_empty():
		_apply_water_colors(_channel_terrain, _channel_shorelines)
		for overlay in [_channel_arrows, _channel_marshes, _channel_overflow, _river_channels]:
			overlay.mesh = null
		return
	var excluded := _apply_basin_colors(_channel_terrain, _channel_shorelines, river_fields)
	var channels: PackedInt32Array = river_fields.water_features.rivers
	var selected_sources := PackedInt32Array()
	for index in range(0, channels.size(), 2):
		selected_sources.append(channels[index])
	excluded.append_array(selected_sources)
	_draw_drainage_arrows(_channel_terrain, _channel_arrows, river_fields.drainage, excluded, _water_footprint(river_fields, _channel_terrain.get_diameter()))
	_set_basin_surface(_channel_terrain, _channel_marshes, river_fields.marsh_vertices)
	_draw_overflow_paths(_channel_terrain, _channel_overflow, river_fields, selected_sources)
	_draw_river_channels(_channel_terrain, _river_channels, river_fields)


func _refresh_local_moisture() -> void:
	local_moisture_fields = _local_terrain.call("get_local_moisture_fields")
	if local_moisture_fields.is_empty():
		_apply_water_colors(_local_terrain, _local_shorelines)
		for overlay in [_local_marshes, _local_overflow, _local_channels]:
			overlay.mesh = null
		return
	_apply_basin_colors(_local_terrain, _local_shorelines, local_moisture_fields,
			local_moisture_fields.local_moisture, MOISTURE_COLORS)
	_set_basin_surface(_local_terrain, _local_marshes, local_moisture_fields.marsh_vertices)
	var selected := PackedInt32Array()
	var channels: PackedInt32Array = local_moisture_fields.water_features.rivers
	for index in range(0, channels.size(), 2):
		selected.append(channels[index])
	_draw_overflow_paths(_local_terrain, _local_overflow, local_moisture_fields, selected)
	_draw_river_channels(_local_terrain, _local_channels, local_moisture_fields)


func _refresh_land_cover() -> void:
	land_cover_fields = _land_cover_terrain.call("get_land_cover_fields")
	_apply_land_cover(_land_cover_terrain, land_cover_fields, _land_cover_shorelines,
			_land_cover_marshes, _land_cover_overflow, _land_cover_channels)


func _apply_land_cover(grid: HexagonalRidgeHexGrid, fields: Dictionary, shorelines: MeshInstance3D,
		marshes: MeshInstance3D, overflow: MeshInstance3D, channels_overlay: MeshInstance3D) -> void:
	if fields.is_empty():
		_apply_water_colors(grid, shorelines)
		for overlay in [marshes, overflow, channels_overlay]:
			overlay.mesh = null
		return
	_apply_basin_colors(grid, shorelines, fields)
	var meshes := grid.get_hex_meshes()
	for index in meshes.size():
		var cover: int = fields.land_cover[index]
		if cover == ClimateSettings.LAND_COVER_NONE:
			continue
		var material := meshes[index].material as ShaderMaterial
		material.set_shader_parameter("biome_color", CLIMATE.COLORS[cover])
	_set_basin_surface(grid, marshes, fields.marsh_vertices)
	var selected := PackedInt32Array()
	var channels: PackedInt32Array = fields.water_features.rivers
	for index in range(0, channels.size(), 2):
		selected.append(channels[index])
	_draw_overflow_paths(grid, overflow, fields, selected)
	_draw_river_channels(grid, channels_overlay, fields)


func _refresh_climate_relief() -> void:
	climate_relief_fields = _relief_terrain.call("get_climate_relief_fields")
	_apply_land_cover(_relief_terrain, climate_relief_fields, _relief_shorelines,
			_relief_marshes, _relief_overflow, _relief_channels)
	# Keep the routing and climate input meshes intact; the display uses the final vertex arrays.
	for child in _relief_surface.get_children():
		_relief_surface.remove_child(child)
		child.queue_free()
	_relief_surface.position = _relief_terrain.position
	var meshes := _relief_terrain.get_hex_meshes()
	for index in meshes.size():
		var instance := MeshInstance3D.new()
		instance.mesh = meshes[index]
		if not climate_relief_fields.is_empty() and climate_relief_fields.relief_tiles.has(index):
			var surface := SurfaceTool.new()
			surface.begin(Mesh.PRIMITIVE_TRIANGLES)
			for vertex: Vector3 in climate_relief_fields.final_vertices[index]:
				surface.add_vertex(vertex)
			surface.generate_normals()
			instance.mesh = surface.commit()
			instance.material_override = meshes[index].material
		_relief_surface.add_child(instance)



func _refresh_final_rendering() -> void:
	_rendering_terrain.call("render_final", _relief_terrain, _relief_terrain.get_render_geometry(),
			_relief_terrain.get_native_land_cover_fields())


func _water_footprint(fields: Dictionary, diameter: float) -> WaterFootprint:
	var wet: PackedVector3Array = fields.lake_vertices.duplicate()
	wet.append_array(fields.marsh_vertices)
	return WaterFootprint.new(wet, diameter * 0.25)


func _point_2d(point: Vector3) -> Vector2:
	return Vector2(point.x, point.z)


func _draw_river_channels(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, fields: Dictionary) -> void:
	overlay.position = grid.position
	var channels: PackedInt32Array = fields.water_features.rivers
	if channels.is_empty():
		overlay.mesh = null
		return
	var tiles := grid.get_biome_preview_tiles(true)
	var centers := TEMPERATURE_SCRIPT.tile_centers(tiles)
	var meshes := grid.get_hex_meshes()
	var diameter := grid.get_diameter()
	var footprint := _water_footprint(fields, diameter)
	var mesh := ImmediateMesh.new()
	var has_rivers := false
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for index in range(0, channels.size(), 2):
		var source := channels[index]
		var destination := channels[index + 1]
		var first := _surface_center(centers[source], meshes[source])
		var last := _surface_center(centers[destination], meshes[destination])
		var crossing := (first + last) * 0.5
		if tiles[source][0] == 3:
			first = crossing
		if tiles[destination][0] == 3:
			last = crossing
		var direction := last - first
		direction.y = 0.0
		var half_width := diameter * lerpf(0.035, 0.09, fields.drainage.normalized_runoff[source])
		half_width *= grid.get_river_width_scale()
		var side := direction.normalized().cross(Vector3.UP) * half_width
		var intervals := footprint.dry_intervals(_point_2d(first), _point_2d(last))
		for segment in range(0, intervals.size(), 2):
			var start := first.lerp(last, intervals[segment])
			var end := first.lerp(last, intervals[segment + 1])
			for point: Vector3 in [start - side, end - side, end + side,
					start - side, end + side, start + side]:
				mesh.surface_add_vertex(point)
			has_rivers = true
	if has_rivers:
		mesh.surface_end()
		overlay.mesh = mesh
	else:
		overlay.mesh = null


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


func _draw_overflow_paths(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, fields: Dictionary,
		selected: PackedInt32Array = PackedInt32Array()) -> void:
	var tiles := grid.get_biome_preview_tiles(true)
	var centers := TEMPERATURE_SCRIPT.tile_centers(tiles)
	var diameter := grid.get_diameter()
	var footprint := _water_footprint(fields, diameter)
	var mesh := ImmediateMesh.new()
	var has_overflow := false
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for basin: Dictionary in fields.water_features.basins:
		var path: PackedInt32Array = basin.overflow
		for index in range(1, path.size()):
			if selected.has(path[index - 1]):
				continue
			var tail := centers[path[index - 1]]
			var tip := centers[path[index]]
			if tiles[path[index]][0] == 3:
				tip = tail.lerp(tip, 0.5)
			tail.y = basin.surface_elevation + 0.06
			tip.y = tail.y
			var intervals := footprint.dry_intervals(_point_2d(tail), _point_2d(tip))
			for segment in range(0, intervals.size(), 2):
				var start := tail.lerp(tip, intervals[segment])
				var end := tail.lerp(tip, intervals[segment + 1])
				if start.distance_to(end) < diameter * 0.02:
					continue
				_append_arrow(mesh, start, end, diameter, 0.045)
				has_overflow = true
	overlay.position = grid.position
	if has_overflow:
		mesh.surface_end()
		overlay.mesh = mesh
	else:
		overlay.mesh = null


func _draw_drainage_arrows(grid: HexagonalRidgeHexGrid, overlay: MeshInstance3D, fields: Dictionary,
		excluded: PackedInt32Array = PackedInt32Array(), footprint: WaterFootprint = null) -> void:
	overlay.position = grid.position
	var centers := TEMPERATURE_SCRIPT.tile_centers(grid.get_biome_preview_tiles(true))
	var meshes := grid.get_hex_meshes()
	var diameter := grid.get_diameter()
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	var has_arrows := false
	for index in fields.downstream.size():
		if fields.contributing_tiles[index] == 0 or excluded.has(index):
			continue
		var center := _surface_center(centers[index], meshes[index])
		var destination: int = fields.downstream[index]
		if destination < 0:
			if footprint != null and footprint.distance_to(_point_2d(center), diameter * 0.12) < diameter * 0.12:
				continue
			var east := Vector3.RIGHT * diameter * 0.11
			var south := Vector3.BACK * diameter * 0.11
			for point: Vector3 in [center - east, center - south, center + east,
					center - east, center + east, center + south]:
				mesh.surface_add_vertex(point)
		else:
			var direction := (centers[destination] - centers[index]).normalized()
			var tail := center - direction * diameter * 0.23
			var tip := center + direction * diameter * 0.23
			if footprint != null:
				var intervals := footprint.dry_intervals(_point_2d(tail), _point_2d(tip))
				var clearance := diameter * 0.09
				if intervals.size() != 2 or not is_zero_approx(intervals[0]) or not is_equal_approx(intervals[1], 1.0) \
						or footprint.distance_to(_point_2d(tip), clearance) < clearance \
						or footprint.distance_to(_point_2d(center), clearance) < clearance:
					continue
			_append_arrow(mesh, tail, tip, diameter, 0.026)
		has_arrows = true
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
	var length := tail.distance_to(tip)
	var neck := tip - direction * minf(diameter * 0.15, length * 0.45)
	var shaft := side * diameter * width
	var head := side * minf(diameter * 0.09, length * 0.25)
	for point: Vector3 in [tail - shaft, neck - shaft, neck + shaft,
			tail - shaft, neck + shaft, tail + shaft, neck - head, tip, neck + head]:
		mesh.surface_add_vertex(point)


func _apply_scalar_colors(grid: HexagonalRidgeHexGrid, field: PackedFloat32Array, palette: Array) -> void:
	var tiles := grid.get_biome_preview_tiles(true)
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
	var tiles := grid.get_biome_preview_tiles(true)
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
		if shared.size() == 2:
			_append_shoreline(mesh, shared[0], shared[1], 0.028)
	mesh.surface_end()
	overlay.mesh = mesh


func _append_shoreline(mesh: ImmediateMesh, left: Vector3, right: Vector3, width: float) -> void:
	var across := (right - left).normalized().cross(Vector3.UP) * width
	for point: Vector3 in [left - across, right - across, right + across,
			left - across, right + across, left + across]:
		mesh.surface_add_vertex(point)
