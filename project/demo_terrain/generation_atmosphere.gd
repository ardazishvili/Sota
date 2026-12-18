@tool
extends "res://demo_terrain/generation_temperature.gd"


func get_atmospheric_fields() -> Dictionary:
	var moisture := PackedFloat32Array()
	var precipitation := PackedFloat32Array()
	var settings := get_climate_settings()
	if settings == null:
		return {"moisture": moisture, "precipitation": precipitation}
	var centers := tile_centers(get_biome_preview_tiles())
	var temperatures := get_temperature_field()
	var ocean_tiles := PackedInt32Array()
	for body: Dictionary in get_water_feature_preview().bodies:
		if body.ocean:
			ocean_tiles.append_array(body.tiles)

	var noise := FastNoiseLite.new()
	noise.seed = settings.get_seed()
	noise.frequency = settings.get_moisture_frequency()
	var ocean_reach := 4.0 * get_diameter()
	for index in centers.size():
		var center := centers[index]
		var distance := INF
		for ocean_tile in ocean_tiles:
			distance = minf(distance, center.distance_to(centers[ocean_tile]))
		# Ocean humidity decreases with distance inland. Seeded noise supplies background variation.
		var ocean_influence := exp(-distance / ocean_reach) if ocean_reach > 0.0 else 0.0
		var background := clampf((noise.get_noise_2d(center.x, center.z) + 1.0) * 0.5, 0.0, 1.0)
		var humidity := lerpf(0.55 * background, 0.75 + 0.25 * background, ocean_influence)
		# Approximate condensation from available humidity and temperature until wind transport is modeled.
		var rainfall := humidity * lerpf(1.0, 0.55, temperatures[index])
		moisture.append(humidity)
		precipitation.append(rainfall)
	return {"moisture": moisture, "precipitation": precipitation}
