extends RefCounted

# Compare native preview values and actual meshes independently of the executor
# diagnostics. The same fixture can run against the B7 extension and current one.
const TOLERANCE := 0.0001


static func compare(expected: Variant, actual: Variant, path: String = "terrain") -> String:
	if typeof(expected) != typeof(actual):
		return "%s has different value types" % path
	match typeof(expected):
		TYPE_DICTIONARY:
			if expected.size() != actual.size():
				return "%s has different dictionary keys" % path
			for key in expected:
				if not actual.has(key):
					return "%s is missing %s" % [path, key]
				var mismatch := compare(expected[key], actual[key], "%s.%s" % [path, key])
				if not mismatch.is_empty():
					return mismatch
		TYPE_ARRAY, TYPE_PACKED_FLOAT32_ARRAY, TYPE_PACKED_FLOAT64_ARRAY, TYPE_PACKED_VECTOR3_ARRAY:
			if expected.size() != actual.size():
				return "%s has different array lengths (%d != %d)" % [path, expected.size(), actual.size()]
			for index in expected.size():
				var mismatch := compare(expected[index], actual[index], "%s[%d]" % [path, index])
				if not mismatch.is_empty():
					return mismatch
		TYPE_FLOAT:
			if not is_finite(expected) or not is_finite(actual) or absf(expected - actual) > TOLERANCE:
				return "%s differs (%s != %s)" % [path, expected, actual]
		TYPE_VECTOR3:
			if not expected.is_finite() or not actual.is_finite() or expected.distance_to(actual) > TOLERANCE:
				return "%s differs (%s != %s)" % [path, expected, actual]
		_:
			if expected != actual:
				return "%s differs" % path
	return ""


static func _surfaces(node: MeshInstance3D) -> Array:
	var surfaces: Array = []
	if node != null and node.mesh != null:
		for index in node.mesh.get_surface_count():
			surfaces.append(node.mesh.surface_get_arrays(index)[Mesh.ARRAY_VERTEX])
	return surfaces


static func _tile_meshes(node: Node) -> Array:
	var result: Array = []
	for child in node.get_children():
		if child is MeshInstance3D:
			result.append(_surfaces(child))
		result.append_array(_tile_meshes(child))
	return result


static func capture_grid(grid: RidgeHexGrid) -> Dictionary:
	var vertices: Array = []
	for mesh: SotaMesh in grid.get_hex_meshes():
		vertices.append(mesh.get_vertices())
	return {
		"summary": grid.get_terrain_snapshot_summary(),
		"biomes": grid.get_biome_preview_tiles(),
		"water": grid.get_water_feature_preview(),
		"drainage": grid.get_drainage_preview(),
		"runoff": grid.get_drainage_fields(),
		"temperature": grid.get_temperature_field(),
		"atmosphere": grid.get_atmospheric_fields(),
		"basins": grid.get_native_basin_fields(),
		"channels": grid.get_native_river_fields(),
		"local_moisture": grid.get_native_local_moisture_fields(),
		"land_cover": grid.get_native_land_cover_fields(),
		"relief": grid.get_native_relief_fields(),
		"overlay": grid.get_climate_overlay(),
		"vertices": vertices,
		"river_mesh": _surfaces(grid.get_node_or_null("RiverNetwork") as MeshInstance3D),
		"water_mesh": _surfaces(grid.get_node_or_null("WaterSurface") as MeshInstance3D),
	}


static func capture_polyhedron(globe: Polyhedron) -> Dictionary:
	return {
		"summary": globe.get_terrain_snapshot_summary(),
		"biomes": globe.get_biome_preview_tiles(),
		"water": globe.get_water_feature_preview(),
		"overlay": globe.get_climate_overlay(),
		"vertices": _tile_meshes(globe),
		"river_mesh": _surfaces(globe.get_node_or_null("RiverNetwork") as MeshInstance3D),
	}


static func capture_suite(parent: Node) -> Dictionary:
	var result := {}
	for rectangular in [false, true]:
		var grid: RidgeHexGrid = RectRidgeHexGrid.new() if rectangular else HexagonalRidgeHexGrid.new()
		parent.add_child(grid)
		grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		grid.set_divisions(3)
		if rectangular:
			grid.set_width(7)
			grid.set_height(5)
			grid.set_clipped_option(true)
		else:
			grid.set_size(4)
			grid.set_excluded_tile_ids(PackedInt32Array([0, 40]))
		var noise := FastNoiseLite.new()
		noise.seed = 137
		noise.frequency = 0.48
		grid.set_hex_noise(noise)
		var count := grid.get_hex_meshes().size()
		var middle := count / 2
		var biomes := "P".repeat(middle) + "W" + "H".repeat(count - middle - 1)
		if rectangular:
			grid.set_biomes(biomes, 5, 7)
		else:
			grid.set_biomes(biomes, 4)
		var climate := ClimateSettings.new()
		climate.set_seed(137)
		grid.set_climate_settings(climate)
		grid.set_marsh_runoff_threshold(0.35)
		grid.set_lake_runoff_threshold(3.0)
		grid.set_river_density(2.0)
		grid.set_climate_relief(0.2, 0.18, 30.0)
		grid.set_render_rivers(true)
		var snapshots := {}
		for stage in range(1, 12):
			grid.generate_terrain(stage)
			snapshots["stage_%d" % stage] = capture_grid(grid)
		grid.set_river_width_scale(1.7)
		snapshots["width"] = capture_grid(grid)
		climate.set_moisture_frequency(0.25)
		snapshots["moisture"] = capture_grid(grid)
		grid.set_lake_runoff_threshold(2.0)
		snapshots["lake_threshold"] = capture_grid(grid)
		grid.set_river_moisture_paths([PackedVector3Array([Vector3(-1, 0, 0), Vector3(1, 0, 0)])])
		snapshots["authored_river"] = capture_grid(grid)
		grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		snapshots["downgrade"] = capture_grid(grid)
		grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
		snapshots["repeat"] = capture_grid(grid)
		grid.set_climate_settings(null)
		snapshots["disabled_climate"] = capture_grid(grid)
		result["rect" if rectangular else "hex"] = snapshots
		grid.free()
	var empty := HexagonalRidgeHexGrid.new()
	parent.add_child(empty)
	empty.set_size(1)
	empty.set_excluded_tile_ids(PackedInt32Array([1, 2, 3, 4, 5, 7, 8]))
	result["empty"] = capture_grid(empty)
	empty.free()
	for globe: Polyhedron in [PrismPolyhedron.new(), NoisePolyhedron.new(), RidgePolyhedron.new()]:
		parent.add_child(globe)
		var noise := FastNoiseLite.new()
		noise.seed = 137
		noise.frequency = 0.97
		if globe is RidgeBasedPolyhedron:
			globe.set_plain_noise(noise)
			globe.set_ridge_noise(noise.duplicate() as FastNoiseLite)
		globe.set_biomes_noise(noise.duplicate() as FastNoiseLite)
		globe.set_patch_resolution(2)
		globe.set_divisions(2)
		globe.set_render_rivers(true)
		var climate := ClimateSettings.new()
		climate.set_seed(137)
		globe.set_climate_settings(climate)
		var snapshots := {"initial": capture_polyhedron(globe)}
		climate.set_seed(271)
		snapshots["climate_edit"] = capture_polyhedron(globe)
		globe.set_render_rivers(false)
		snapshots["render_disabled"] = capture_polyhedron(globe)
		globe.set_patch_resolution(2)
		snapshots["repeat"] = capture_polyhedron(globe)
		result[globe.get_class()] = snapshots
		globe.free()
	return result
