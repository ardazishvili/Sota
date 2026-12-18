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
			elif not features.rivers.is_empty() or not features.basins.is_empty() or not grid.get_climate_overlay().is_empty():
				error = "stage 2 produced results from later generation stages"
			else:
				grid.generate_terrain(RidgeHexGrid.STAGE_COMPLETE)
				grid.set_biomes(biomes, SIZE)
				if grid.get_water_feature_preview().rivers.is_empty() or grid.get_climate_overlay().is_empty():
					error = "switching back to complete generation did not restore hydrology and climate"
	grid.free()
	return error
