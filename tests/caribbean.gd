# Run with Godot --headless --path project --script ../tests/caribbean.gd
extends SceneTree

const Shoreline := preload("res://demo_terrain/caribbean/shoreline.gd")


func _initialize() -> void:
	call_deferred("_check")


func _check() -> void:
	var scene := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	root.add_child(scene)
	var grid: HexagonalRidgeHexGrid = scene.terrain
	var tiles := grid.get_biome_preview_tiles()
	var water := grid.get_water_feature_preview()
	var coast: PackedVector2Array = scene.outlines[0]
	assert(water.bodies.size() == 1 and water.bodies[0].ocean)
	assert(water.bodies[0].tiles.size() == 41 and water.shorelines.size() == 52)
	assert(scene.outlines.size() == 1 and coast.size() == 27 and coast[0] != coast[-1])
	for endpoint: Vector2 in [coast[0], coast[-1]]:
		var count := 0
		for tile: Array in tiles:
			for corner: Vector3 in tile[1]:
				if Shoreline.key(corner) == Vector2i((endpoint * 10000.0).round()):
					count += 1
		assert(count == 2) # The third incident tile lies outside the map.

	# Add a single isolated inland tile only to the fixture.
	var rows: Array = scene.ROWS.duplicate()
	rows[3] = "PPPPWPPPPP"
	grid.set_biomes("".join(rows), scene.RINGS)
	water = grid.get_water_feature_preview()
	var paths := Shoreline.trace(grid.get_biome_preview_tiles(), water.shorelines)
	assert(water.bodies.size() == 2 and water.shorelines.size() == 64)
	assert(paths.size() == 2 and paths[0] == coast)
	assert(paths[1].size() == 7 and paths[1][0] == paths[1][-1])
	print("Caribbean B1 passed: 26 open edges, 6 closed lake edges")
	quit()
