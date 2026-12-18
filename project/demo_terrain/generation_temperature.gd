@tool
extends HexagonalRidgeHexGrid


func get_temperature_field() -> PackedFloat32Array:
	return calculate(self)


# Prototype temperature field for a bounded grid in the northern hemisphere.
static func calculate(grid: HexagonalRidgeHexGrid) -> PackedFloat32Array:
	var settings := grid.get_climate_settings()
	var temperatures := PackedFloat32Array()
	if settings == null:
		return temperatures
	var tiles := grid.get_biome_preview_tiles()
	var meshes := grid.get_hex_meshes()
	var centers := tile_centers(tiles)
	var north := INF
	var south := -INF
	for center in centers:
		north = minf(north, center.z)
		south = maxf(south, center.z)

	var noise := FastNoiseLite.new()
	noise.seed = settings.get_seed() ^ 0x5EED137
	noise.frequency = settings.get_temperature_frequency()
	for index in centers.size():
		var center := centers[index]
		var latitude := inverse_lerp(north, south, center.z) if south > north else 0.5
		var summit := 0.0
		for vertex: Vector3 in meshes[index].get_vertices():
			summit = maxf(summit, vertex.y)
		var temperature := lerpf(0.10, 0.95, latitude)
		temperature += 0.20 * noise.get_noise_2d(center.x, center.z)
		temperature -= summit * settings.get_elevation_cooling()
		temperatures.append(clampf(temperature, 0.0, 1.0))
	return temperatures


static func tile_centers(tiles: Array) -> PackedVector3Array:
	var centers := PackedVector3Array()
	for tile: Array in tiles:
		var center := Vector3.ZERO
		var corners: PackedVector3Array = tile[1]
		for corner in corners:
			center += corner
		centers.append(center / corners.size())
	return centers
