@tool
extends "res://demo_terrain/generation_drainage.gd"

const BasinSettings = preload("res://demo_terrain/generation_basin_settings.gd")

@export var basin_settings: BasinSettings = BasinSettings.new():
	set(value):
		if basin_settings != null and basin_settings.changed.is_connected(_basin_settings_changed):
			basin_settings.changed.disconnect(_basin_settings_changed)
		basin_settings = value
		if basin_settings != null:
			basin_settings.changed.connect(_basin_settings_changed)
		if is_node_ready():
			_basin_settings_changed()


func _ready() -> void:
	if basin_settings != null and not basin_settings.changed.is_connected(_basin_settings_changed):
		basin_settings.changed.connect(_basin_settings_changed)
	_basin_settings_changed()


func _basin_settings_changed() -> void:
	if basin_settings == null:
		climate_overlay_changed.emit()
		return
	set_marsh_runoff_threshold(basin_settings.marsh_runoff_threshold)
	set_lake_runoff_threshold(basin_settings.lake_runoff_threshold)
	set_marsh_runoff_threshold(basin_settings.marsh_runoff_threshold)


func get_basin_fields() -> Dictionary:
	return get_native_basin_fields() if basin_settings != null else {}
