@tool
extends "res://demo_terrain/generation_channels.gd"


func get_local_moisture_fields() -> Dictionary:
	var result := get_river_fields()
	var settings := get_climate_settings()
	if result.is_empty() or settings == null:
		return {}
	var atmospheric: PackedFloat32Array = get_atmospheric_fields().moisture
	var shore_proximity: PackedFloat32Array = result.shore_proximity
	var river_proximity: PackedFloat32Array = result.river_proximity
	var local := PackedFloat32Array()
	var shoreline_boost := settings.get_shore_moisture_boost()
	var river_boost := settings.get_river_moisture_boost()
	for index in atmospheric.size():
		var moisture := atmospheric[index] + shore_proximity[index] * shoreline_boost
		moisture += river_proximity[index] * river_boost
		local.append(clampf(moisture, 0.0, 1.0))
	result.local_moisture = local
	return result
