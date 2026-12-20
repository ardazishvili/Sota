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
	set_channel_runoff_threshold(channel_settings.runoff_threshold)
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
	return get_native_river_fields() if channel_settings != null else {}
