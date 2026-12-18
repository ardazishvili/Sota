@tool
extends "res://demo_terrain/generation_drainage.gd"

@export_range(0.0, 12.0, 0.05, "or_greater") var marsh_runoff_threshold := 0.35:
	set(value):
		marsh_runoff_threshold = clampf(value, 0.0, lake_runoff_threshold)
		climate_overlay_changed.emit()

@export_range(0.0, 12.0, 0.05, "or_greater") var lake_runoff_threshold := 5.0:
	set(value):
		lake_runoff_threshold = maxf(value, marsh_runoff_threshold)
		climate_overlay_changed.emit()


func get_basin_fields() -> Dictionary:
	if get_generation_stage() != STAGE_DRAINAGE_AND_RUNOFF:
		return {}
	var initial := get_drainage_fields()
	var result := preview_terminal_basins(initial.runoff, marsh_runoff_threshold, lake_runoff_threshold)
	if not result.is_empty():
		result.drainage = accumulate_runoff(result.drainage, initial.local_runoff)
	return result
