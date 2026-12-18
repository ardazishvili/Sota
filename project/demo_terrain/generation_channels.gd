@tool
extends "res://demo_terrain/generation_basins.gd"

@export_range(0.05, 12.0, 0.05, "or_greater") var channel_runoff_threshold := 1.0:
	set(value):
		channel_runoff_threshold = maxf(value, 0.05)
		biome_preview_changed.emit()


func get_river_fields() -> Dictionary:
	var result := get_basin_fields()
	if result.is_empty():
		return result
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
			channel_runoff_threshold / get_river_density(), maxi(roundi(8.0 * get_river_length()), 1))
	if selection.is_empty():
		return {}
	features.rivers = selection.rivers
	result.river_proximity = selection.river_proximity
	result.wet_tiles = wet_tiles
	return result
