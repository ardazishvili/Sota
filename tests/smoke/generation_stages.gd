extends RefCounted

const REFERENCE = preload("res://terrain_reference.gd")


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
	if error.is_empty():
		error = _check_snapshot_summary(parent)
	if error.is_empty():
		error = _check_executor_trace(parent)
	if error.is_empty():
		error = _check_render_geometry(parent)
	if error.is_empty():
		error = _check_surface_attributes(parent)
	if error.is_empty():
		error = _check_vegetation(parent)
	if error.is_empty():
		error = _check_typed_hydrology(parent)
	if error.is_empty():
		error = _check_typed_relief(parent)
	if error.is_empty():
		error = _check_polyhedron_executor(parent)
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

		# Compare all native previews and meshes, including actual rendered surfaces.
		var mismatch := REFERENCE.compare(REFERENCE.capture_grid(fresh), REFERENCE.capture_grid(incremental))
		if not mismatch.is_empty():
			incremental.free()
			fresh.free()
			return "full and incremental reference mismatch: %s" % mismatch

		# Stage 11's additional typed outputs must also agree after different edit sequences.
		incremental.set_shore_banks_enabled(true)
		incremental.set_climate_surface_enabled(true)
		incremental.set_vegetation_enabled(true)
		incremental.set_vegetation_density(2.0)
		incremental.set_vegetation_density(0.7)
		fresh.set_vegetation_density(0.7)
		fresh.set_vegetation_enabled(true)
		fresh.set_climate_surface_enabled(true)
		fresh.set_shore_banks_enabled(true)
		mismatch = REFERENCE.compare(fresh.get_render_geometry(), incremental.get_render_geometry())
		if not mismatch.is_empty():
			incremental.free()
			fresh.free()
			return "full and incremental typed rendering mismatch: %s" % mismatch

		# Stage targets must discard every later result while retaining authored base tiles.
		incremental.set_render_rivers(true)
		var rendered := REFERENCE.capture_grid(incremental)
		var river_surfaces: Array = rendered.river_mesh
		var river_triangles := 0
		for vertices: PackedVector3Array in river_surfaces:
			river_triangles += vertices.size() / 3
		if rendered.summary.counts.river_surface_geometry != river_triangles:
			incremental.free()
			fresh.free()
			return "typed river triangle count differs from rendered mesh"
		var basin: Dictionary = rendered.basins
		if rendered.summary.counts.water_surface_geometry != basin.water_surfaces_by_id.size() + basin.marsh_surfaces_by_id.size():
			incremental.free()
			fresh.free()
			return "typed water surface tile count differs from basin preview"
		incremental.set_render_rivers(false)
		var hidden := REFERENCE.capture_grid(incremental)
		if not hidden.river_mesh.is_empty() or hidden.summary.counts.river_surface_geometry != 0:
			incremental.free()
			fresh.free()
			return "render toggle retained river geometry"
		incremental.set_render_rivers(true)
		incremental.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		if not incremental.get_temperature_field().is_empty() or not incremental.get_native_relief_fields().is_empty() or not incremental.get_drainage_preview().downstream.is_empty():
			incremental.free()
			fresh.free()
			return "stage 1 retained later stage results"
		var downgraded := REFERENCE.capture_grid(incremental)
		if not downgraded.river_mesh.is_empty() or not downgraded.water_mesh.is_empty():
			incremental.free()
			fresh.free()
			return "stage downgrade retained rendered water or river geometry"
		incremental.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
		if incremental.get_native_relief_fields() != before:
			incremental.free()
			fresh.free()
			return "stage target changes did not restore identical terrain"
		mismatch = REFERENCE.compare(rendered, REFERENCE.capture_grid(incremental))
		if not mismatch.is_empty():
			incremental.free()
			fresh.free()
			return "render geometry was not restored after downgrade: %s" % mismatch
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


static func _check_snapshot_summary(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	grid.set_size(1)
	grid.set_biomes("PPPWPPP", 1)
	grid.set_climate_settings(ClimateSettings.new())
	var stage_outputs := [
		["base_geometry", "base_biomes", "base_hydrology", "topology"],
		["initial_water_classification"],
		["temperature"],
		["atmospheric_moisture", "precipitation"],
		["initial_routing", "local_runoff", "initial_accumulated_runoff"],
		["terminal_basins", "final_hydrology", "final_water_classification", "wet_tiles", "basin_routing", "accumulated_runoff", "water_levels"],
		["selected_channels", "river_proximity", "shore_proximity"],
		["local_moisture"],
		["land_cover", "snow_potential"],
		["final_geometry"],
		["water_surface_geometry", "river_surface_geometry", "river_geometry_diagnostics"],
	]
	for stage in range(1, 12) + range(10, 0, -1):
		grid.generate_terrain(stage)
		var meshes := grid.get_hex_meshes()
		var preview := grid.get_water_feature_preview()
		var summary := grid.get_terrain_snapshot_summary()
		if summary.tile_count != 7 or summary.counts.base_geometry != 7:
			grid.free()
			return "snapshot summary has incorrect tile count at stage %d" % stage
		for index in stage_outputs.size():
			for field in stage_outputs[index]:
				if summary.available.has(field) != (index < stage):
					grid.free()
					return "snapshot availability mismatch for %s at stage %d" % [field, stage]
		if grid.get_hex_meshes() != meshes or grid.get_water_feature_preview() != preview:
			grid.free()
			return "snapshot summary changed native terrain"
	grid.free()
	var polyhedron := PrismPolyhedron.new()
	parent.add_child(polyhedron)
	polyhedron.set_patch_resolution(1)
	var summary := polyhedron.get_terrain_snapshot_summary()
	var tile_count := polyhedron.get_biome_preview_tiles().size()
	polyhedron.free()
	if tile_count == 0 or summary.tile_count != tile_count or summary.available.has("precipitation"):
		return "polyhedron snapshot summary has incorrect coverage"
	return ""


static func _check_render_geometry(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	grid.set_size(3)
	grid.set_divisions(3)
	grid.set_excluded_tile_ids(PackedInt32Array([4]))
	var count := grid.get_hex_meshes().size()
	var middle := count / 2
	var noise := FastNoiseLite.new()
	noise.seed = 137
	noise.frequency = 0.48
	grid.set_hex_noise(noise)
	grid.set_biomes("P".repeat(middle) + "W" + "H".repeat(count - middle - 1), 3)
	grid.set_climate_settings(ClimateSettings.new())
	grid.set_render_rivers(true)
	grid.set_shore_banks_enabled(false)
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if not grid.get_render_geometry().is_empty():
		grid.free()
		return "stage 10 exposed completed render geometry"
	var relief := grid.get_native_relief_fields()
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var disabled := grid.get_render_geometry()
	if disabled.is_empty() or disabled.tile_ids.size() != count or disabled.tile_ids.has(4) \
			or disabled.final_vertices.size() != count or disabled.water_tile_ids.is_empty():
		grid.free()
		return "render projection did not preserve sparse tile identifiers"
	if not disabled.shore_banks_by_id.is_empty() or not disabled.river_mouth_vertices.is_empty():
		grid.free()
		return "disabled shore generation produced shore geometry"
	var meshes := grid.get_hex_meshes()
	for index in disabled.tile_ids.size():
		var tile_id: int = disabled.tile_ids[index]
		if not disabled.final_vertices.has(tile_id) or disabled.final_vertices[tile_id] != meshes[index].get_vertices():
			grid.free()
			return "render projection final triangles differ from native terrain"
	for tile_id: int in disabled.water_tile_ids:
		if not disabled.tile_ids.has(tile_id):
			grid.free()
			return "render projection contains water for an absent tile"
	grid.set_shore_banks_enabled(true)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage == 11 else "reused"
		if entry.status != expected:
			grid.free()
			return "shore geometry toggle invalidated unrelated pass %s" % entry["pass"]
	var enabled := grid.get_render_geometry()
	if not grid.get_shore_banks_enabled() or enabled.shore_banks_by_id.is_empty():
		grid.free()
		return "enabled shore generation did not produce shore geometry"
	for tile_id: int in enabled.shore_banks_by_id:
		var triangles: PackedVector3Array = enabled.shore_banks_by_id[tile_id]
		if not enabled.tile_ids.has(tile_id) or enabled.water_tile_ids.has(tile_id) \
				or triangles.is_empty() or triangles.size() % 3 != 0:
			grid.free()
			return "shore geometry is not attributed to a valid land tile"
		for vertex: Vector3 in triangles:
			if not vertex.is_finite():
				grid.free()
				return "shore geometry contains non-finite vertices"
	if enabled.river_mouth_vertices.size() % 3 != 0:
		grid.free()
		return "river mouth geometry contains incomplete triangles"
	for field in ["tile_ids", "final_vertices", "water_vertices", "marsh_vertices", "river_vertices", "water_tile_ids"]:
		if enabled[field] != disabled[field]:
			grid.free()
			return "shore geometry toggle changed %s" % field
	if grid.get_native_relief_fields() != relief or grid.get_hex_meshes() != meshes:
		grid.free()
		return "shore geometry toggle changed relief preview or replaced terrain meshes"
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if not grid.get_render_geometry().is_empty():
		grid.free()
		return "stage downgrade retained render projection"
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var mismatch := REFERENCE.compare(enabled, grid.get_render_geometry())
	grid.free()
	return "render projection was not restored after downgrade: %s" % mismatch if not mismatch.is_empty() else ""


static func _check_surface_attributes(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	grid.set_size(3)
	grid.set_divisions(3)
	grid.set_excluded_tile_ids(PackedInt32Array([4]))
	var count := grid.get_hex_meshes().size()
	var middle := count / 2
	grid.set_biomes("P".repeat(middle) + "W" + "H".repeat(count - middle - 1), 3)
	grid.set_climate_settings(ClimateSettings.new())
	grid.set_climate_surface_enabled(true)
	grid.set_surface_blend_width(0.16)
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var error := _verify_surface_attributes(grid)
	grid.free()
	return error


static func _verify_surface_attributes(grid: HexagonalRidgeHexGrid) -> String:
	var geometry := grid.get_render_geometry()
	var attributes: Dictionary = geometry.get("surface_attributes_by_id", {})
	if not grid.get_climate_surface_enabled() or attributes.size() != geometry.tile_ids.size() or attributes.has(4):
		return "surface attributes did not preserve sparse tile identifiers"
	var found_boundary := false
	var found_neighbour := false
	for tile_id: int in geometry.tile_ids:
		if not attributes.has(tile_id):
			return "surface attributes missing tile"
		var entry: Dictionary = attributes[tile_id]
		if entry.surface_cover == ClimateSettings.LAND_COVER_NONE:
			return "surface tile has no substrate cover"
		if entry.blend_neighbours.size() != 6:
			return "surface attributes did not retain the six edge slots"
		for neighbour: int in entry.blend_neighbours:
			if neighbour == -1:
				found_boundary = true
				continue
			if neighbour == tile_id or not attributes.has(neighbour):
				return "surface neighbor references absent or identical tile"
			if not attributes[neighbour].blend_neighbours.has(tile_id):
				return "surface neighbor relationship is not reciprocal"
			found_neighbour = true
	if not found_boundary or not found_neighbour:
		return "surface neighbor fixture did not exercise edges and boundaries"
	var relief := grid.get_native_relief_fields()
	var previous := grid.get_hex_meshes()
	grid.set_surface_blend_width(0.3)
	if not is_equal_approx(grid.get_surface_blend_width(), 0.3):
		return "surface blend radius setting did not update"
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage == 11 else "reused"
		if entry.status != expected:
			return "surface width invalidated unrelated pass %s" % entry["pass"]
	var changed := grid.get_render_geometry()
	for tile_id: int in geometry.tile_ids:
		var old: Dictionary = attributes[tile_id]
		var current: Dictionary = changed.surface_attributes_by_id[tile_id]
		if current.blend_inner_radius >= old.blend_inner_radius or current.blend_outer_radius <= old.blend_outer_radius:
			return "surface width did not change blend radii"
		if current.blend_neighbours != old.blend_neighbours or current.surface_cover != old.surface_cover:
			return "surface width changed neighbor topology or substrate cover"
	if grid.get_native_relief_fields() != relief or grid.get_hex_meshes() != previous:
		return "surface width replaced terrain or changed relief"
	grid.set_climate_surface_enabled(false)
	if grid.get_climate_surface_enabled() or grid.get_render_geometry().has("surface_attributes_by_id"):
		return "disabled surface attributes retained typed output"
	grid.set_climate_surface_enabled(true)
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if not grid.get_render_geometry().is_empty():
		return "stage downgrade retained surface attributes"
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var mismatch := REFERENCE.compare(changed, grid.get_render_geometry())
	if not mismatch.is_empty():
		return "surface attributes differed after stage restoration: %s" % mismatch
	grid.set_climate_settings(null)
	var fallback: Dictionary = grid.get_render_geometry().get("surface_attributes_by_id", {})
	if fallback.size() != geometry.tile_ids.size():
		return "missing climate lost surface fallback"
	for tile_id: int in fallback:
		var entry: Dictionary = fallback[tile_id]
		if entry.surface_cover != ClimateSettings.LAND_COVER_GRASSLAND or entry.snow_coverage:
			return "missing climate did not use snow-free grassland fallback"
	return ""


static func _check_vegetation(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	grid.set_size(4)
	grid.set_divisions(3)
	grid.set_excluded_tile_ids(PackedInt32Array([4]))
	var count := grid.get_hex_meshes().size()
	var middle := count / 2
	grid.set_biomes("P".repeat(middle) + "W" + "P".repeat(count - middle - 1), 4)
	grid.set_climate_settings(ClimateSettings.new())
	grid.set_vegetation_enabled(true)
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var error := _verify_vegetation(grid)
	grid.free()
	return error


static func _verify_vegetation(grid: HexagonalRidgeHexGrid) -> String:
	var geometry := grid.get_render_geometry()
	var initial: Array = geometry.get("vegetation_instances", [])
	if initial.is_empty():
		return "vegetation fixture produced no plants"
	var wet: PackedVector3Array = geometry.water_vertices.duplicate()
	wet.append_array(geometry.marsh_vertices)
	wet.append_array(geometry.river_vertices)
	if wet.is_empty():
		return "vegetation fixture did not exercise wet surfaces"
	for plant: Dictionary in initial:
		if plant.tile_id == 4 or not geometry.tile_ids.has(plant.tile_id):
			return "vegetation instance references absent tile"
		if plant.position.y < 0 or plant.scale.x <= 0 or plant.scale.y <= 0:
			return "vegetation instance has invalid transform"
		var vertices: PackedVector3Array = geometry.final_vertices[plant.tile_id]
		var ground_found := false
		for index in range(0, vertices.size(), 3):
			var a := vertices[index]
			var b := vertices[index + 1]
			var c := vertices[index + 2]
			var hit: Variant = Geometry3D.ray_intersects_triangle(plant.position + Vector3.UP, Vector3.DOWN, a, b, c)
			if hit != null and hit.distance_to(plant.position) < 0.0001 and absf((b - a).cross(c - a).normalized().y) >= 0.65:
				ground_found = true
				break
		if not ground_found:
			return "vegetation instance has no qualifying ground triangle"
		var point := Vector2(plant.position.x, plant.position.z)
		for index in range(0, wet.size(), 3):
			var triangle := PackedVector2Array()
			for corner in 3:
				triangle.append(Vector2(wet[index + corner].x, wet[index + corner].z))
			if Geometry2D.is_point_in_polygon(point, triangle):
				return "vegetation instance intersects wet footprint"
			for corner in 3:
				var nearest := Geometry2D.get_closest_point_to_segment(point, triangle[corner], triangle[(corner + 1) % 3])
				if point.distance_to(nearest) + 0.0001 < grid.get_diameter() * 0.07:
					return "vegetation instance violates wet clearance"
	grid.set_vegetation_density(0.0)
	if not grid.get_render_geometry().vegetation_instances.is_empty():
		return "zero density retained vegetation"
	for entry: Dictionary in grid.get_terrain_execution_trace():
		if entry.status != ("executed" if entry.stage == 11 else "reused"):
			return "vegetation density invalidated unrelated pass"
	grid.set_vegetation_density(1.0)
	if grid.get_render_geometry().vegetation_instances != initial:
		return "vegetation placement changed after restoring density"
	grid.set_vegetation_enabled(false)
	if grid.get_render_geometry().has("vegetation_instances"):
		return "disabled vegetation retained output"
	grid.set_vegetation_enabled(true)
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if not grid.get_render_geometry().is_empty():
		return "stage downgrade retained vegetation"
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	if grid.get_render_geometry().vegetation_instances != initial:
		return "vegetation placement changed after stage restoration"
	grid.set_climate_settings(null)
	if not grid.get_render_geometry().vegetation_instances.is_empty():
		return "missing climate retained vegetation"
	grid.set_size(1)
	grid.set_excluded_tile_ids(PackedInt32Array([1, 2, 3, 4, 5, 7, 8]))
	grid.set_climate_settings(ClimateSettings.new())
	# An empty grid completes only the base pass, so rendering is unavailable.
	if not grid.get_render_geometry().is_empty() or grid.get_terrain_snapshot_summary().available.has("vegetation_instances"):
		return "empty layout retained vegetation or tile geometry"
	grid.set_excluded_tile_ids(PackedInt32Array())
	if not grid.get_render_geometry().has("vegetation_instances"):
		return "restoring an empty layout did not restore vegetation availability"
	return ""


static func _check_executor_trace(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.set_size(1)
	grid.set_biomes("PPPWPPP", 1)
	var climate := ClimateSettings.new()
	grid.set_climate_settings(climate)
	grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
	var trace := grid.get_terrain_execution_trace()
	if trace.size() != 11:
		grid.free()
		return "executor did not report all eleven stages"
	for entry: Dictionary in trace:
		if entry.status != "reused":
			grid.free()
			return "unchanged full generation reran %s" % entry["pass"]
	var meshes := grid.get_hex_meshes()
	grid.set_render_rivers(true)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage == 11 else "reused"
		if entry.status != expected:
			grid.free()
			return "render toggle invalidation mismatch for %s" % entry["pass"]
	grid.set_river_width_scale(1.7)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage >= 10 else "reused"
		if entry.status != expected:
			grid.free()
			return "river width invalidation mismatch for %s" % entry["pass"]
	grid.set_river_density(2.0)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage >= 7 else "reused"
		if entry.status != expected:
			grid.free()
			return "river density invalidation mismatch for %s" % entry["pass"]
	climate.set_seed(123)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage >= 3 else "reused"
		if entry.status != expected:
			grid.free()
			return "climate seed invalidation mismatch for %s" % entry["pass"]
	var before_temperature := grid.get_temperature_field()
	climate.set_moisture_frequency(0.37)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		var expected := "executed" if entry.stage >= 4 else "reused"
		if entry.status != expected:
			grid.free()
			return "moisture frequency invalidation mismatch for %s" % entry["pass"]
	if grid.get_temperature_field() != before_temperature:
		grid.free()
		return "moisture frequency changed temperature"
	var preview := grid.get_atmospheric_fields()
	var saved := grid.get_atmospheric_fields()
	var changed_moisture: PackedFloat32Array = preview.moisture
	var changed_precipitation: PackedFloat32Array = preview.precipitation
	changed_moisture.fill(-1.0)
	changed_precipitation.fill(-1.0)
	preview.moisture = changed_moisture
	preview.precipitation = changed_precipitation
	if preview == saved or grid.get_atmospheric_fields() != saved:
		grid.free()
		return "editing atmospheric preview changed typed climate state"
	grid.set_climate_settings(null)
	for entry: Dictionary in grid.get_terrain_execution_trace():
		if entry.stage in [3, 4, 8, 9] and entry.status != "skipped":
			grid.free()
			return "disabled climate pass was not skipped: %s" % entry["pass"]
	if grid.get_hex_meshes() != meshes:
		grid.free()
		return "non-base invalidation replaced terrain meshes"
	grid.free()
	return ""


static func _check_typed_hydrology(parent: Node) -> String:
	for weighted in [false, true]:
		var grid := HexagonalRidgeHexGrid.new()
		parent.add_child(grid)
		grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
		grid.set_size(5)
		grid.set_excluded_tile_ids(PackedInt32Array([0]))
		var count := grid.get_hex_meshes().size()
		var middle := count / 2
		grid.set_biomes("P".repeat(middle) + "W" + "H".repeat(count - middle - 1), 5)
		if weighted:
			grid.set_climate_settings(ClimateSettings.new())
		grid.set_marsh_runoff_threshold(0.35)
		grid.set_lake_runoff_threshold(3.0)
		grid.set_river_density(2.0)
		grid.generate_terrain(RidgeHexGrid.STAGE_DRAINAGE_AND_RUNOFF)
		var initial := grid.get_drainage_fields()
		var marsh := grid.get_marsh_runoff_threshold() if weighted else 24.0
		var lake := grid.get_lake_runoff_threshold() if weighted else 80.0
		var expected := grid.preview_terminal_basins(initial.runoff, marsh, lake)
		expected.drainage = grid.accumulate_runoff(expected.drainage, initial.local_runoff)
		grid.generate_terrain(RidgeHexGrid.STAGE_BASINS)
		if grid.get_native_basin_fields() != expected:
			grid.free()
			return "typed basin results differ from native preview (weighted=%s)" % weighted
		var threshold := grid.get_channel_runoff_threshold() / grid.get_river_density() if weighted else roundf(8.0 / grid.get_river_density())
		var channels := grid.select_channels_for_basins(expected.duplicate(true), threshold, roundi(8.0 * grid.get_river_length()))
		grid.generate_terrain(RidgeHexGrid.STAGE_CHANNELS)
		if grid.get_native_river_fields() != channels:
			grid.free()
			return "typed channel results differ from native preview (weighted=%s)" % weighted
		grid.free()
	return ""


static func _check_typed_relief(parent: Node) -> String:
	var grid := HexagonalRidgeHexGrid.new()
	parent.add_child(grid)
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	grid.set_size(3)
	grid.set_divisions(3)
	grid.set_biomes("P".repeat(grid.get_hex_meshes().size()), 3)
	var base: Array = []
	for mesh: SotaMesh in grid.get_hex_meshes():
		base.append(mesh.get_vertices())
	var climate := ClimateSettings.new()
	climate.set_temperature_cutoffs(Vector2(0.01, 0.02))
	climate.set_moisture_cutoffs(Vector2(0.95, 0.99))
	grid.set_climate_settings(climate)
	grid.generate_terrain(RidgeHexGrid.STAGE_LAND_COVER)
	var expected := grid.calculate_climate_relief(grid.get_native_land_cover_fields(), 0.2, 0.1, 25.0)
	grid.set_climate_relief(0.2, 0.1, 25.0)
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if grid.get_native_relief_fields() != expected:
		grid.free()
		return "typed relief differs from native preview"
	grid.set_climate_relief(0.2, 0.1, 25.0, true)
	var continuous := grid.get_native_relief_fields()
	if continuous.relief_tiles.is_empty():
		grid.free()
		return "continuous dune fixture generated no relief"
	var protected_index: int = continuous.relief_tiles[0]
	var center := Vector3.ZERO
	var points: PackedVector3Array = grid.get_biome_preview_tiles()[protected_index][1]
	for point in points:
		center += point
	center /= points.size()
	grid.set_river_moisture_paths([PackedVector3Array([center - Vector3(1, 0, 0), center + Vector3(1, 0, 0)])])
	if grid.get_hex_meshes()[protected_index].get_vertices() != base[protected_index]:
		grid.free()
		return "authored river corridor retained continuous relief"
	grid.clear_river_moisture_paths()
	if grid.get_native_relief_fields() != continuous:
		grid.free()
		return "clearing authored corridor did not restore identical relief"
	grid.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	for index in base.size():
		if grid.get_hex_meshes()[index].get_vertices() != base[index]:
			grid.free()
			return "stage downgrade failed to restore base geometry"
	grid.generate_terrain(RidgeHexGrid.STAGE_CLIMATE_RELIEF)
	if grid.get_native_relief_fields() != continuous:
		grid.free()
		return "repeated continuous relief differs after stage downgrade"
	grid.set_climate_settings(null)
	for index in base.size():
		if grid.get_hex_meshes()[index].get_vertices() != base[index]:
			grid.free()
			return "disabled climate retained relief displacement"
	grid.free()
	return ""


static func _check_polyhedron_executor(parent: Node) -> String:
	for globe: Polyhedron in [PrismPolyhedron.new(), NoisePolyhedron.new(), RidgePolyhedron.new()]:
		parent.add_child(globe)
		var noise := FastNoiseLite.new()
		noise.seed = 137
		noise.frequency = 0.97
		if globe is RidgeBasedPolyhedron:
			globe.set_plain_noise(noise)
			globe.set_ridge_noise(noise)
		globe.set_biomes_noise(noise)
		globe.set_patch_resolution(1)
		var stages := [1, 5, 6, 7, 9, 10, 11]
		var trace := globe.get_terrain_execution_trace()
		if trace.size() != stages.size():
			globe.free()
			return "polyhedron profile did not execute its seven passes"
		for index in stages.size():
			var expected := "skipped" if stages[index] == 9 else "executed"
			if trace[index].stage != stages[index] or trace[index].status != expected:
				globe.free()
				return "polyhedron profile stage or status mismatch"
		var tiles := globe.get_biome_preview_tiles()
		var water := globe.get_water_feature_preview()
		var summary := globe.get_terrain_snapshot_summary()
		for field in ["base_geometry", "base_hydrology", "initial_routing", "terminal_basins", "selected_channels", "final_geometry"]:
			if not summary.available.has(field):
				globe.free()
				return "polyhedron profile missing field %s" % field
		for field in ["precipitation", "atmospheric_moisture", "local_runoff", "snow_potential"]:
			if summary.available.has(field):
				globe.free()
				return "polyhedron profile invented field %s" % field
		var climate := ClimateSettings.new()
		globe.set_climate_settings(climate)
		for entry: Dictionary in globe.get_terrain_execution_trace():
			var expected := "executed" if entry.stage == 9 else "reused"
			if entry.status != expected:
				globe.free()
				return "polyhedron climate edit invalidated unrelated pass %s" % entry["pass"]
		if globe.get_climate_overlay().size() != tiles.size():
			globe.free()
			return "polyhedron climate overlay changed tile coverage"
		climate.set_seed(271)
		for entry: Dictionary in globe.get_terrain_execution_trace():
			var expected := "executed" if entry.stage == 9 else "reused"
			if entry.status != expected:
				globe.free()
				return "polyhedron climate seed invalidated unrelated pass %s" % entry["pass"]
		globe.set_render_rivers(true)
		for entry: Dictionary in globe.get_terrain_execution_trace():
			var expected := "executed" if entry.stage == 11 else "reused"
			if entry.status != expected:
				globe.free()
				return "polyhedron render toggle invalidated unrelated pass %s" % entry["pass"]
		if globe.get_biome_preview_tiles() != tiles or globe.get_water_feature_preview() != water:
			globe.free()
			return "polyhedron climate or render edit changed geometry or hydrology"
		globe.set_patch_resolution(1)
		if globe.get_biome_preview_tiles() != tiles or globe.get_water_feature_preview() != water:
			globe.free()
			return "polyhedron repeat generation changed stable topology or routing"
		globe.set_climate_settings(null)
		if not globe.get_climate_overlay().is_empty() or globe.get_terrain_snapshot_summary().available.has("land_cover"):
			globe.free()
			return "polyhedron disabled climate retained results"
		globe.free()
	return ""
