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
	return error


static func _check_drainage_stage(grid: HexagonalRidgeHexGrid, biomes: String, size: int, initial_water: Dictionary) -> String:
	grid.generate_terrain(RidgeHexGrid.STAGE_DRAINAGE_AND_RUNOFF)
	grid.set_biomes(biomes, size)
	if grid.get_water_feature_preview() != initial_water or not grid.get_climate_overlay().is_empty():
		return "stage 5 changed initial water classification or generated later stages"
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
	grid.set_river_density(4.0)
	grid.set_river_length(0.25)
	if grid.get_drainage_preview() != drainage or grid.get_water_feature_preview() != initial_water:
		return "stage 7 channel controls changed stage 5 drainage or initial water classification"
	return ""
