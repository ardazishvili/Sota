extends RefCounted


static func run(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	const SIZE := 8
	const TILE_COUNT := 217
	var biomes := "P".repeat(108) + "W" + "P".repeat(108)
	grid.set_size(SIZE)
	grid.set_divisions(2)
	grid.set_climate_settings(ClimateSettings.new())
	grid.set_render_rivers(true)
	grid.set_biomes(biomes, SIZE)
	var error := ""
	var original_drainage := grid.get_drainage_preview()
	var original_features := grid.get_water_feature_preview()
	grid.set_climate_relief(0.2, 0.2, 0.0)
	grid.set_river_density(3.0)
	grid.set_river_length(2.0)
	var changed_drainage := grid.get_drainage_preview()
	var changed_features := grid.get_water_feature_preview()
	if changed_drainage != original_drainage or changed_features.bodies != original_features.bodies \
			or changed_features.basins != original_features.basins:
		grid.free()
		return "river settings after climate relief changed drainage or basin classification"
	if grid.get_water_feature_preview().rivers.is_empty() or grid.get_climate_overlay().is_empty():
		error = "complete generation fixture has no rivers or climate overlay"
	else:
		grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		grid.set_biomes(biomes, SIZE)
		grid.set_river_density(2.0)
		grid.set_river_length(2.0)
		grid.set_climate_relief(0.2, 0.2, 0.0)
		grid.get_climate_settings().set_seed(137)
		var features := grid.get_water_feature_preview()
		var network := grid.get_node_or_null("RiverNetwork") as MeshInstance3D
		if grid.get_hex_meshes().size() != TILE_COUNT:
			error = "stage 1 did not generate the expected tiles"
		elif not features.bodies.is_empty() or not features.shorelines.is_empty() \
				or not features.rivers.is_empty() or not features.basins.is_empty():
			error = "stage 1 generated hydrology"
		elif not grid.get_climate_overlay().is_empty():
			error = "stage 1 generated a climate overlay"
		elif network != null and network.mesh != null:
			error = "stage 1 retained a river mesh"
		else:
			grid.generate_terrain(RidgeHexGrid.STAGE_INITIAL_WATER_BODIES)
			grid.set_biomes("W" + biomes.substr(1), SIZE)
			features = grid.get_water_feature_preview()
			var oceans := 0
			var lakes := 0
			for body: Dictionary in features.bodies:
				if body.ocean:
					oceans += 1
				else:
					lakes += 1
			if oceans != 1 or lakes != 1 or features.shorelines.is_empty():
				error = "stage 2 did not classify initial water bodies and shorelines"
			elif not features.rivers.is_empty() or not features.basins.is_empty() or not grid.get_climate_overlay().is_empty() \
					or not grid.get_drainage_preview().downstream.is_empty():
				error = "stage 2 produced results from later generation stages"
			else:
				error = _check_drainage_stage(grid, "W" + biomes.substr(1), SIZE, features)
				if error.is_empty():
					grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
					grid.set_biomes(biomes, SIZE)
					if grid.get_water_feature_preview().rivers.is_empty() or grid.get_climate_overlay().is_empty():
						error = "switching back to complete generation did not restore hydrology and climate"
	grid.free()
	if error.is_empty():
		error = _check_regeneration_order(parent)
	if error.is_empty():
		error = _check_climate_edge_fixtures(parent)
	return error


static func _check_drainage_stage(grid: HexagonalRidgeHexGrid, biomes: String, size: int, initial_water: Dictionary) -> String:
	grid.generate_terrain(RidgeHexGrid.STAGE_DRAINAGE_AND_RUNOFF)
	grid.set_biomes(biomes, size)
	if grid.get_water_feature_preview() != initial_water or not grid.get_climate_overlay().is_empty():
		return "stage 5 changed initial water classification or generated later stages"
	var climate_error := _check_atmospheric_fields(grid)
	if not climate_error.is_empty():
		return climate_error
	var drainage := grid.get_drainage_preview()
	if drainage.downstream.size() != biomes.length() or drainage.runoff.size() != biomes.length():
		return "stage 5 drainage preview is not aligned with the terrain"
	var accumulated := false
	for index in drainage.downstream.size():
		var count: int = drainage.runoff[index]
		var target: int = drainage.downstream[index]
		if biomes[index] == "W":
			if count != 0 or target != -1:
				return "stage 5 assigned drainage to an initial water tile"
		else:
			if count < 1:
				return "stage 5 land tile has no runoff"
			if target >= 0 and drainage.runoff[target] > 0 and drainage.runoff[target] <= count:
				return "stage 5 downstream runoff did not accumulate"
			accumulated = accumulated or count > 1
	if not accumulated:
		return "stage 5 fixture did not exercise runoff accumulation"
	var runoff := PackedFloat32Array()
	for count: int in drainage.runoff:
		runoff.append(float(count))
	var basin_preview := grid.preview_terminal_basins(runoff, 1.0, 2.0)
	if basin_preview.is_empty() or basin_preview.drainage.downstream.size() != biomes.length() \
			or not basin_preview.water_features.rivers.is_empty():
		return "stage 6 basin preview did not preserve drainage layout or selected rivers too early"
	if grid.get_drainage_preview() != drainage or grid.get_water_feature_preview() != initial_water:
		return "stage 6 basin preview changed stage 5 routing or initial water classification"
	var water_tiles := PackedInt32Array()
	for body: Dictionary in basin_preview.water_features.bodies:
		water_tiles.append_array(body.tiles)
	var channels := grid.preview_river_channels(basin_preview.drainage.downstream, runoff, water_tiles, 1.0, 8)
	if channels.is_empty() or channels.rivers.is_empty() or channels.river_proximity.size() != runoff.size() \
			or channels.shore_proximity.size() != runoff.size():
		return "stage 7 channel selection did not generate channels or proximity"
	for index in water_tiles:
		if not is_equal_approx(channels.shore_proximity[index], 1.0):
			return "stage 8 shoreline influence did not include a water source"
	var shifted_vertices: Array[PackedVector3Array] = []
	for mesh: SotaMesh in grid.get_hex_meshes():
		var vertices := mesh.get_vertices()
		for index in vertices.size():
			vertices[index].y += 0.125
		shifted_vertices.append(vertices)
	for hex_edges in [false, true]:
		grid.set_hex_edge_rivers(hex_edges)
		var ribbons := grid.preview_river_ribbons(channels.rivers, runoff, water_tiles)
		var shifted := grid.preview_river_ribbons(channels.rivers, runoff, water_tiles, shifted_vertices)
		if ribbons.is_empty() or ribbons.size() != shifted.size():
			return "stage 11 native ribbon preview did not preserve the triangle layout"
		for index in ribbons.size():
			if not shifted[index].is_equal_approx(ribbons[index] + Vector3.UP * 0.125):
				return "stage 11 native river ribbons did not follow final terrain elevations"
	var surface_size := 0
	var expected_lake_tiles := PackedInt32Array()
	for basin: Dictionary in basin_preview.water_features.basins:
		if not basin.marsh:
			expected_lake_tiles.append_array(basin.tiles)
		for index in range(1, basin.overflow.size()):
			if basin_preview.drainage.downstream[basin.overflow[index - 1]] != basin.overflow[index]:
				return "stage 6 overflow does not match the downstream routing"
	for tile_index: int in basin_preview.lake_surfaces:
		var vertices: PackedVector3Array = basin_preview.lake_surfaces[tile_index]
		if not expected_lake_tiles.has(tile_index) or vertices.size() != 18:
			return "stage 6 lake surface did not occupy a complete hexagonal tile"
		var area := 0.0
		for index in range(0, vertices.size(), 3):
			area += absf((vertices[index + 1] - vertices[index]).cross(vertices[index + 2] - vertices[index]).y) * 0.5
		if not is_equal_approx(area, 3.0 * sqrt(3.0) * pow(grid.get_diameter(), 2.0) / 8.0):
			return "stage 6 lake geometry did not cover its complete hexagonal footprint"
		surface_size += vertices.size()
	if surface_size != basin_preview.lake_vertices.size() or basin_preview.lake_surfaces.size() != expected_lake_tiles.size():
		return "stage 6 lake geometry and lake classification disagree"
	if basin_preview.water_vertices.size() != basin_preview.water_levels.size() * 18:
		return "stage 11 water geometry must use one complete hexagon per water tile"
	for body: Dictionary in basin_preview.water_features.bodies:
		var level: float = basin_preview.water_levels[body.tiles[0]]
		for tile_index: int in body.tiles:
			if not is_equal_approx(basin_preview.water_levels[tile_index], level):
				return "stage 11 connected water tiles must share one surface elevation"

	var relief_fields := basin_preview.duplicate(true)
	relief_fields.drainage = grid.accumulate_runoff(basin_preview.drainage, runoff)
	relief_fields = grid.select_channels_for_basins(relief_fields, 1.0, 8)
	relief_fields = grid.calculate_land_cover(grid.calculate_local_moisture(relief_fields))
	var base_vertices: Array[PackedVector3Array] = []
	for mesh: SotaMesh in grid.get_hex_meshes():
		base_vertices.append(mesh.get_vertices())
	var relief := grid.calculate_climate_relief(relief_fields.duplicate(true), 0.25, 0.2, 35.0)
	var repeated := grid.calculate_climate_relief(relief_fields.duplicate(true), 0.25, 0.2, 35.0)
	if relief.final_vertices != repeated.final_vertices or relief.river_vertices != repeated.river_vertices:
		return "repeated relief generation changed final geometry"
	for index in base_vertices.size():
		if grid.get_hex_meshes()[index].get_vertices() != base_vertices[index]:
			return "native relief preview mutated base geometry"

	grid.set_river_density(4.0)
	grid.set_river_length(0.25)
	if grid.get_drainage_preview() != drainage or grid.get_water_feature_preview() != initial_water:
		return "stage 7 channel controls changed stage 5 drainage or initial water classification"
	return ""

static func _check_atmospheric_fields(grid: HexagonalRidgeHexGrid) -> String:
	var settings := grid.get_climate_settings()
	var tiles := grid.get_biome_preview_tiles()
	var meshes := grid.get_hex_meshes()
	var centers := PackedVector3Array()
	var north := INF
	var south := -INF
	for tile in tiles:
		var center := Vector3.ZERO
		for point in tile[1]:
			center += point
		center /= tile[1].size()
		centers.append(center)
		north = minf(north, center.z)
		south = maxf(south, center.z)
	var oceans := PackedInt32Array()
	for body in grid.get_water_feature_preview().bodies:
		if body.ocean:
			oceans.append_array(body.tiles)
	var temperature_noise := FastNoiseLite.new()
	temperature_noise.seed = settings.seed ^ 0x5EED137
	temperature_noise.frequency = settings.temperature_frequency
	var moisture_noise := FastNoiseLite.new()
	moisture_noise.seed = settings.seed
	moisture_noise.frequency = settings.moisture_frequency
	var temperatures := grid.get_temperature_field()
	var atmosphere := grid.get_atmospheric_fields()
	if temperatures.size() != centers.size() or atmosphere.moisture.size() != centers.size():
		return "native climate fields do not match tile count"
	for index in centers.size():
		var center := centers[index]
		var summit := 0.0
		for vertex in meshes[index].get_vertices():
			summit = maxf(summit, vertex.y)
		var latitude := inverse_lerp(north, south, center.z) if south > north else 0.5
		var temperature := clampf(lerpf(0.10, 0.95, latitude) + 0.20 * temperature_noise.get_noise_2d(center.x, center.z) - summit * settings.elevation_cooling, 0.0, 1.0)
		var distance := INF
		for ocean in oceans:
			distance = minf(distance, center.distance_to(centers[ocean]))
		var influence := exp(-distance / (4.0 * grid.get_diameter()))
		var background := clampf((moisture_noise.get_noise_2d(center.x, center.z) + 1.0) * 0.5, 0.0, 1.0)
		var humidity := lerpf(0.55 * background, 0.75 + 0.25 * background, influence)
		if absf(temperatures[index] - temperature) > 0.0001 or absf(atmosphere.moisture[index] - humidity) > 0.0001 or absf(atmosphere.precipitation[index] - humidity * lerpf(1.0, 0.55, temperature)) > 0.0001:
			return "native climate fields differ from the prototype"
	var shore := PackedFloat32Array()
	var river := PackedFloat32Array()
	shore.resize(centers.size())
	river.resize(centers.size())
	shore.fill(0.5)
	river.fill(0.25)
	var fields := grid.calculate_local_moisture({"shore_proximity": shore, "river_proximity": river,
			"wet_tiles": PackedInt32Array([0])})
	fields = grid.calculate_land_cover(fields)
	if fields.land_cover.size() != centers.size() or fields.snow.size() != centers.size():
		return "native local moisture and land cover fields do not match tile count"
	for index in centers.size():
		var local := clampf(atmosphere.moisture[index] + 0.5 * settings.shore_moisture_boost + 0.25 * settings.river_moisture_boost, 0.0, 1.0)
		if absf(fields.local_moisture[index] - local) > 0.0001:
			return "native local moisture differs from the prototype"
		var cover := ClimateSettings.LAND_COVER_NONE
		if index != 0 and tiles[index][0] != 3:
			var t := int(temperatures[index] >= settings.temperature_cutoffs.x) + int(temperatures[index] >= settings.temperature_cutoffs.y)
			var m := int(local >= settings.moisture_cutoffs.x) + int(local >= settings.moisture_cutoffs.y)
			cover = ClimateSettings.LAND_COVER_COLD_DESERT + t * 3 + m
		if fields.land_cover[index] != cover:
			return "native land cover differs from the prototype"
	settings.river_moisture_boost = 0.3
	if grid.get_atmospheric_fields() != atmosphere or grid.get_temperature_field() != temperatures:
		return "local moisture changed atmospheric fields"
	return ""

static func _check_regeneration_order(parent: Node) -> String:
	for rectangular in [false, true]:
		var incremental: RidgeHexGrid = RectRidgeHexGrid.new() if rectangular else HexagonalRidgeHexGrid.new()
		var fresh: RidgeHexGrid = RectRidgeHexGrid.new() if rectangular else HexagonalRidgeHexGrid.new()
		for grid in [incremental, fresh]:
			parent.add_child(grid)
			grid.set_divisions(3)
			if rectangular:
				grid.set_width(7)
				grid.set_height(5)
				grid.set_clipped_option(true)
			else:
				grid.set_size(5)
				grid.set_excluded_tile_ids(PackedInt32Array([0]))
			grid.set_climate_settings(ClimateSettings.new())
		# Identical explicit biome layout, including an enclosed water tile.
		var count := incremental.get_hex_meshes().size()
		var half := count / 2
		var biomes := "P".repeat(half) + "W" + "H".repeat(count - half - 1)
		if rectangular:
			incremental.set_biomes(biomes, 5, 7)
		else:
			incremental.set_biomes(biomes, 5)
		incremental.set_climate_relief(0.23, 0.18, 30.0)
		incremental.get_climate_settings().seed = 271
		incremental.set_river_density(1.7)
		incremental.set_river_length(1.2)
		incremental.get_climate_settings().moisture_frequency = 0.25
		incremental.get_climate_settings().river_moisture_boost = 0.31
		incremental.set_marsh_runoff_threshold(0.35)
		incremental.set_lake_runoff_threshold(3.0)
		incremental.set_hex_edge_rivers(true)

		fresh.get_climate_settings().seed = 271
		fresh.get_climate_settings().moisture_frequency = 0.25
		fresh.get_climate_settings().river_moisture_boost = 0.31
		fresh.set_river_length(1.2)
		fresh.set_river_density(1.7)
		fresh.set_marsh_runoff_threshold(0.35)
		fresh.set_lake_runoff_threshold(3.0)
		fresh.set_hex_edge_rivers(true)
		fresh.set_climate_relief(0.23, 0.18, 30.0)
		if rectangular:
			fresh.set_biomes(biomes, 5, 7)
		else:
			fresh.set_biomes(biomes, 5)

		var before := incremental.get_native_relief_fields()
		var after := fresh.get_native_relief_fields()
		if before.is_empty() or before != after:
			incremental.free()
			fresh.free()
			return "full and incremental generation differ for identical final settings (rectangular=%s)" % rectangular

		# Stage targets must discard every later result while retaining authored base tiles.
		incremental.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		if not incremental.get_temperature_field().is_empty() or not incremental.get_native_relief_fields().is_empty() or not incremental.get_drainage_preview().downstream.is_empty():
			incremental.free()
			fresh.free()
			return "stage 1 retained later stage results"
		incremental.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
		if incremental.get_native_relief_fields() != before:
			incremental.free()
			fresh.free()
			return "stage target changes did not restore identical terrain"
		incremental.free()
		fresh.free()
	return ""


static func _check_climate_edge_fixtures(parent: Node) -> String:
	var fixtures := [
		{"name": "all-water", "biomes": "W".repeat(7), "expected_ocean": true},
		{"name": "no-ocean", "biomes": "P".repeat(7), "expected_ocean": false},
		{"name": "single-tile", "biomes": "P", "expected_ocean": false},
		{"name": "excluded-tile", "biomes": "P".repeat(6), "expected_ocean": false,
			"excluded": PackedInt32Array([1])},
	]
	for fixture: Dictionary in fixtures:
		# Hexagonal size is the number of rings, with a minimum of one.
		var grid: RidgeHexGrid = RectRidgeHexGrid.new() if fixture.name == "single-tile" else HexagonalRidgeHexGrid.new()
		parent.add_child(grid)
		grid.set_divisions(2)
		grid.generate_terrain(RidgeHexGrid.STAGE_ATMOSPHERE)
		if grid is RectRidgeHexGrid:
			grid.set_width(1)
			grid.set_height(1)
		else:
			grid.set_size(1)
			if fixture.has("excluded"):
				grid.set_excluded_tile_ids(fixture.excluded)
		grid.set_climate_settings(ClimateSettings.new())
		if grid.get_hex_meshes().size() != fixture.biomes.length():
			grid.free()
			return "%s fixture has an unexpected tile count" % fixture.name
		if grid is RectRidgeHexGrid:
			grid.set_biomes(fixture.biomes, 1, 1)
		else:
			grid.set_biomes(fixture.biomes, 1)

		var tiles := grid.get_biome_preview_tiles()
		var temperatures := grid.get_temperature_field()
		var atmosphere := grid.get_atmospheric_fields()
		var water := grid.get_water_feature_preview()
		var has_ocean := false
		for body: Dictionary in water.bodies:
			has_ocean = has_ocean or body.ocean
		if tiles.is_empty() or temperatures.size() != tiles.size() \
				or atmosphere.moisture.size() != tiles.size() \
				or atmosphere.precipitation.size() != tiles.size():
			grid.free()
			return "%s climate fields do not match its tiles" % fixture.name
		if has_ocean != fixture.expected_ocean:
			grid.free()
			return "%s fixture has unexpected ocean classification" % fixture.name
		for index in tiles.size():
			if tiles[index][0] != (3 if fixture.expected_ocean else 0):
				grid.free()
				return "%s fixture did not apply its authored biomes" % fixture.name
			if not is_finite(temperatures[index]) or not is_finite(atmosphere.moisture[index]) \
					or not is_finite(atmosphere.precipitation[index]):
				grid.free()
				return "%s fixture produced a non-finite climate value" % fixture.name
			if fixture.name == "all-water" and atmosphere.moisture[index] < 0.75 \
					or not fixture.expected_ocean and atmosphere.moisture[index] > 0.55:
				grid.free()
				return "%s fixture used an invalid ocean moisture influence" % fixture.name
		if fixture.name == "excluded-tile" and tiles.size() != 6:
			grid.free()
			return "excluded-tile fixture did not omit the excluded tile"
		grid.free()
	return ""
