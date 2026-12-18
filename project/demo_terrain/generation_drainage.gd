@tool
extends "res://demo_terrain/generation_atmosphere.gd"


func get_drainage_fields() -> Dictionary:
	var native := get_drainage_preview()
	var downstream: PackedInt32Array = native.downstream
	var contributing_tiles: PackedInt32Array = native.runoff
	var local_runoff := PackedFloat32Array()
	local_runoff.resize(downstream.size())
	var precipitation: PackedFloat32Array = get_atmospheric_fields().precipitation
	for index in downstream.size():
		if contributing_tiles[index] > 0:
			local_runoff[index] = precipitation[index] if precipitation.size() == downstream.size() else 1.0
	return accumulate_runoff(native, local_runoff)


static func accumulate_runoff(native: Dictionary, local_runoff: PackedFloat32Array) -> Dictionary:
	var downstream: PackedInt32Array = native.downstream
	var contributing_tiles: PackedInt32Array = native.runoff
	var runoff := local_runoff.duplicate()
	var order: Array[int] = []
	for index in downstream.size():
		if contributing_tiles[index] > 0:
			order.append(index)
	# Each downstream land tile has more contributing tiles than its upstream neighbour.
	# The existing unweighted accumulation therefore gives a valid order for weighted runoff.
	order.sort_custom(func(a: int, b: int) -> bool:
		return contributing_tiles[a] < contributing_tiles[b] or (contributing_tiles[a] == contributing_tiles[b] and a < b))
	for source in order:
		var destination := downstream[source]
		if destination >= 0 and contributing_tiles[destination] > 0:
			runoff[destination] += runoff[source]
	var peak := 0.0
	for value in runoff:
		peak = maxf(peak, value)
	var normalized_runoff := PackedFloat32Array()
	for value in runoff:
		normalized_runoff.append(sqrt(value / peak) if peak > 0.0 else 0.0)
	return {"downstream": downstream, "contributing_tiles": contributing_tiles,
		"local_runoff": local_runoff, "runoff": runoff, "normalized_runoff": normalized_runoff}
