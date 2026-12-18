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
		climate_overlay_changed.emit()


func _ready() -> void:
	if basin_settings != null and not basin_settings.changed.is_connected(_basin_settings_changed):
		basin_settings.changed.connect(_basin_settings_changed)


func _basin_settings_changed() -> void:
	climate_overlay_changed.emit()


func get_basin_fields() -> Dictionary:
	if get_generation_stage() != STAGE_DRAINAGE_AND_RUNOFF or basin_settings == null:
		return {}
	var initial := get_drainage_fields()
	var result := preview_terminal_basins(initial.runoff, basin_settings.marsh_runoff_threshold,
			basin_settings.lake_runoff_threshold)
	if not result.is_empty():
		result.drainage = accumulate_runoff(result.drainage, initial.local_runoff)
	return result
