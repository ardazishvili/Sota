@tool
extends RefCounted

var parent: Node
var track_progress: bool
var bridge := TerrainValidationBridge.new()

# The Python runner validates and resolves every case before starting Godot.
const CLIMATE_KEYS = ["climate_enabled", "climate_seed", "temperature_frequency", "moisture_frequency",
	"temperature_cutoffs", "moisture_cutoffs", "river_moisture_boost", "shore_moisture_boost", "elevation_cooling"]
const GRID_SETTERS = {
	"tile_diameter": "set_diameter", "frame_enabled": "set_frame_state", "frame_offset": "set_frame_offset",
	"plain_hill_gain": "set_biomes_plain_hill_gain", "hill_level_ratio": "set_biomes_hill_level_ratio",
	"ridge_top_offset": "set_ridge_top_offset", "ridge_bottom_offset": "set_ridge_bottom_offset",
	"ridge_variation_min": "set_ridge_variation_min_bound", "ridge_variation_max": "set_ridge_variation_max_bound",
	"river_width_scale": "set_river_width_scale", "river_length": "set_river_length",
	"river_density": "set_river_density", "hex_edge_rivers": "set_hex_edge_rivers",
	"latitude_moisture": "set_latitude_moisture", "moisture_gradient_irregularity": "set_moisture_gradient_irregularity",
	"restrict_tundra_neighbors": "set_restrict_tundra_neighbors", "marsh_runoff_threshold": "set_marsh_runoff_threshold",
	"lake_runoff_threshold": "set_lake_runoff_threshold", "channel_runoff_threshold": "set_channel_runoff_threshold",
	"smooth_normals": "set_smooth_normals", "shore_banks_enabled": "set_shore_banks_enabled",
	"climate_surface_enabled": "set_climate_surface_enabled", "surface_blend_width": "set_surface_blend_width",
	"vegetation_enabled": "set_vegetation_enabled", "vegetation_density": "set_vegetation_density",
}
const NOISE_ENUMS = {
	"algorithm": ["simplex", "simplex_smooth", "cellular", "perlin", "value_cubic", "value"],
	"fractal_type": ["none", "fbm", "ridged", "ping_pong"],
	"cellular_distance_function": ["euclidean", "euclidean_squared", "manhattan", "hybrid"],
	"cellular_return_type": ["cell_value", "distance", "distance2", "distance2_add", "distance2_sub",
		"distance2_mul", "distance2_div"],
	"domain_warp_type": ["simplex", "simplex_reduced", "basic_grid"],
	"domain_warp_fractal_type": ["none", "progressive", "independent"],
}


func _init(container: Node, progress := false) -> void:
	parent = container
	track_progress = progress


func vector3(values: Array) -> Vector3:
	return Vector3(values[0], values[1], values[2])


func noise(settings: Variant) -> FastNoiseLite:
	if settings == null:
		return null
	var resource := FastNoiseLite.new()
	for key in settings:
		var value: Variant = settings[key]
		if key in NOISE_ENUMS:
			value = NOISE_ENUMS[key].find(value)
		elif key == "offset":
			value = vector3(value)
		resource.set("noise_type" if key == "algorithm" else key, value)
	return resource


func climate(settings: Dictionary) -> ClimateSettings:
	if not settings.climate_enabled:
		return null
	var resource := ClimateSettings.new()
	resource.set_seed(settings.climate_seed)
	resource.set_temperature_frequency(settings.temperature_frequency)
	resource.set_moisture_frequency(settings.moisture_frequency)
	resource.set_temperature_cutoffs(Vector2(settings.temperature_cutoffs[0], settings.temperature_cutoffs[1]))
	resource.set_moisture_cutoffs(Vector2(settings.moisture_cutoffs[0], settings.moisture_cutoffs[1]))
	resource.set_elevation_cooling(settings.elevation_cooling)
	resource.set_river_moisture_boost(settings.river_moisture_boost)
	resource.set_shore_moisture_boost(settings.shore_moisture_boost)
	return resource


func make_terrain(settings: Dictionary) -> Node:
	var terrain: Node
	match settings.layout:
		"hexagonal_grid": terrain = HexagonalRidgeHexGrid.new()
		"rectangular_grid": terrain = RectRidgeHexGrid.new()
		"polyhedron":
			match settings.polyhedron_mesh_style:
				"prism": terrain = PrismPolyhedron.new()
				"noise": terrain = NoisePolyhedron.new()
				"ridge": terrain = RidgePolyhedron.new()
	if track_progress:
		bridge.track_passes(terrain)
	parent.add_child(terrain)
	if terrain is RidgeHexGrid:
		terrain.generate_terrain(RidgeHexGrid.STAGE_BASE_TERRAIN)
	return terrain


func apply_settings(terrain: Node, settings: Dictionary, changes: Dictionary) -> void:
	if "divisions" in changes:
		terrain.set_divisions(settings.divisions)
	if "biome_thresholds" in changes or "biome_elevation_range" in changes:
		var biomes := BiomeSettings.new()
		biomes.set_thresholds(vector3(settings.biome_thresholds))
		biomes.set_elevation_range(Vector2(settings.biome_elevation_range[0], settings.biome_elevation_range[1]))
		terrain.set_biome_settings(biomes)
	if "biome_noise" in changes:
		terrain.set_biomes_noise(noise(settings.biome_noise))
	if terrain is RidgeHexGrid:
		for key in GRID_SETTERS:
			if key in changes:
				terrain.call(GRID_SETTERS[key], settings[key])
		if "plain_hill_noise" in changes:
			terrain.set_hex_noise(noise(settings.plain_hill_noise))
		if "ridge_noise" in changes:
			terrain.set_ridge_noise(noise(settings.ridge_noise))
		if "dune_height" in changes or "tundra_height" in changes or "dune_direction_degrees" in changes or "continuous_dunes" in changes:
			terrain.set_climate_relief(settings.dune_height, settings.tundra_height,
				settings.dune_direction_degrees, settings.continuous_dunes)
		if terrain is HexagonalRidgeHexGrid:
			if "grid_size" in changes:
				terrain.set_size(settings.grid_size)
			if "excluded_tile_ids" in changes:
				terrain.set_excluded_tile_ids(PackedInt32Array(settings.excluded_tile_ids))
		else:
			if "grid_width" in changes:
				terrain.set_width(settings.grid_width)
			if "grid_height" in changes:
				terrain.set_height(settings.grid_height)
			if "clipped" in changes:
				terrain.set_clipped_option(settings.clipped)
	else:
		if "patch_resolution" in changes:
			terrain.set_patch_resolution(settings.patch_resolution)
		if terrain is PrismPolyhedron:
			for biome in ["water", "plain", "hill", "mountain"]:
				var key: String = "prism_" + biome + "_height"
				if key in changes:
					terrain.call("set_" + biome + "_height", settings[key])
		elif terrain is RidgeBasedPolyhedron:
			if "plain_hill_noise" in changes:
				terrain.set_plain_noise(noise(settings.plain_hill_noise))
			if "ridge_noise" in changes:
				terrain.set_ridge_noise(noise(settings.ridge_noise))
			if "compression_factor" in changes:
				terrain.set_compression_factor(settings.compression_factor)
			if "smooth_normals" in changes:
				terrain.set_smooth_normals(settings.smooth_normals)
			if terrain is RidgePolyhedron:
				for key in ["ridge_top_offset", "ridge_bottom_offset"]:
					if key in changes:
						terrain.call("set_" + key, settings[key])
				if "hill_level_ratio" in changes:
					terrain.set_biomes_hill_level_ratio(settings.hill_level_ratio)
	for key in CLIMATE_KEYS:
		if key in changes:
			terrain.set_climate_settings(climate(settings))
			break
	if "render_rivers" in changes:
		terrain.set_render_rivers(settings.render_rivers)


func apply_authored(grid: RidgeHexGrid, data: Dictionary) -> void:
	if data.authored_biomes != null:
		if grid is HexagonalRidgeHexGrid:
			grid.set_biomes(data.authored_biomes, data.settings.grid_size)
		else:
			grid.set_biomes(data.authored_biomes, data.settings.grid_height, data.settings.grid_width)
	if data.authored_rivers != null:
		var paths := []
		var widths := []
		for path in data.authored_rivers:
			var points := PackedVector3Array()
			for point in path.points:
				points.append(vector3(point))
			paths.append(points)
			if not path.widths.is_empty():
				widths.append(PackedFloat32Array(path.widths))
		grid.set_river_moisture_paths(paths, widths)


func configured_terrain(data: Dictionary, settings: Dictionary) -> Node:
	var terrain := make_terrain(settings)
	apply_settings(terrain, settings, settings)
	if terrain is RidgeHexGrid:
		apply_authored(terrain, data)
	return terrain


func sample(terrain: Node, data: Dictionary, stage: int) -> Dictionary:
	var result := bridge.run(terrain, stage, data.limits)
	result["snapshot"] = bridge.snapshot(terrain)
	return result


func compare_paths(terrain: Node, data: Dictionary, settings: Dictionary, stage: int) -> Dictionary:
	var samples := {"repeat": sample(terrain, data, stage)}
	var fresh := configured_terrain(data, settings)
	samples["full"] = sample(fresh, data, stage)
	fresh.free()
	if stage > 1:
		var downgraded := bridge.run(terrain, 1, data.limits)
		if downgraded.get("status") != "completed":
			return samples
		samples["restored"] = sample(terrain, data, stage)
	# Change both controls, then restore them in the opposite order.
	var changes := {"render_rivers": not settings.render_rivers, "climate_enabled": not settings.climate_enabled}
	for key in changes:
		apply_settings(terrain, changes.merged(settings), {key: changes[key]})
	for key in ["climate_enabled", "render_rivers"]:
		apply_settings(terrain, settings, {key: settings[key]})
	samples["edited"] = sample(terrain, data, stage)
	return samples


func run(data: Dictionary, compare := false, inspect := false) -> Dictionary:
	var settings: Dictionary = data.settings.duplicate(true)
	var terrain := configured_terrain(data, settings)
	var stage: int = data.maximum_stage
	var results := []
	var edits: Array = data.edits.duplicate()
	edits.push_front({"settings": {}, "maximum_stage": stage})
	for edit in edits:
		if not results.is_empty() and results.back().get("status") != "completed":
			break
		settings.merge(edit.settings, true)
		if not edit.settings.is_empty():
			apply_settings(terrain, settings, edit.settings)
		stage = edit.maximum_stage
		results.append(bridge.run(terrain, stage, data.limits))
		if inspect:
			results.back()["snapshot"] = bridge.snapshot(terrain)
	var report := {"case_id": data.case_id, "steps": results}
	if compare:
		report["snapshot"] = bridge.snapshot(terrain)
		if results.back().get("status") == "completed":
			report["comparisons"] = compare_paths(terrain, data, settings, stage)
	if inspect:
		# The editor owns the native grid until another case or edit is selected.
		report["grid"] = terrain
	else:
		terrain.free()
	return report
