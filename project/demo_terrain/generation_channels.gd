@tool
extends "res://demo_terrain/generation_basins.gd"

const ChannelSettings = preload("res://demo_terrain/generation_channel_settings.gd")

@export var channel_settings: ChannelSettings = ChannelSettings.new():
	set(value):
		if channel_settings != null and channel_settings.changed.is_connected(_channel_settings_changed):
			channel_settings.changed.disconnect(_channel_settings_changed)
		channel_settings = value
		if channel_settings != null:
			channel_settings.changed.connect(_channel_settings_changed)
		if is_node_ready():
			if channel_settings == null:
				biome_preview_changed.emit()
			else:
				_channel_settings_changed()

var _syncing_channels := false


func _ready() -> void:
	super._ready()
	biome_preview_changed.connect(_update_channel_settings)
	if channel_settings != null and not channel_settings.changed.is_connected(_channel_settings_changed):
		channel_settings.changed.connect(_channel_settings_changed)
	_channel_settings_changed()


func _channel_settings_changed() -> void:
	if _syncing_channels or not is_node_ready() or channel_settings == null:
		return
	_syncing_channels = true
	set_river_density(channel_settings.density)
	set_river_length(channel_settings.length)
	set_river_width_scale(channel_settings.width_scale)
	_syncing_channels = false
	biome_preview_changed.emit()


func _update_channel_settings() -> void:
	if _syncing_channels or channel_settings == null:
		return
	_syncing_channels = true
	channel_settings.density = get_river_density()
	channel_settings.length = get_river_length()
	channel_settings.width_scale = get_river_width_scale()
	_syncing_channels = false


func get_river_fields() -> Dictionary:
	var result := get_basin_fields()
	if result.is_empty() or channel_settings == null:
		return {}
	var features: Dictionary = result.water_features
	var downstream: PackedInt32Array = result.drainage.downstream.duplicate()
	var wet_regions := PackedInt32Array()
	wet_regions.resize(downstream.size())
	wet_regions.fill(-1)
	var wet_tiles := PackedInt32Array()
	var region := 0
	for body: Dictionary in features.bodies:
		for index: int in body.tiles:
			wet_regions[index] = region
			wet_tiles.append(index)
		region += 1
	var overflow_sources := PackedInt32Array()
	for basin: Dictionary in features.basins:
		if basin.marsh:
			for index: int in basin.tiles:
				wet_regions[index] = region
				wet_tiles.append(index)
			region += 1
		var path: PackedInt32Array = basin.overflow
		for index in range(path.size() - 1):
			overflow_sources.append(path[index])
	# Water bodies receive drainage. Only explicit overflow links can leave a flooded tile.
	for index in downstream.size():
		if wet_regions[index] < 0 or downstream[index] < 0:
			continue
		if not overflow_sources.has(index) or wet_regions[downstream[index]] == wet_regions[index]:
			downstream[index] = -1
	var selection := preview_river_channels(downstream, result.drainage.runoff, wet_tiles,
			channel_settings.runoff_threshold / channel_settings.density, maxi(roundi(8.0 * channel_settings.length), 1))
	if selection.is_empty():
		return {}
	features.rivers = selection.rivers
	result.river_proximity = selection.river_proximity
	result.shore_proximity = selection.shore_proximity
	result.wet_tiles = wet_tiles
	return result
