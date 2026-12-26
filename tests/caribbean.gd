# Run with Godot --headless --path project --script ../tests/caribbean.gd
extends SceneTree

const Shoreline := preload("res://demo_terrain/caribbean/shoreline.gd")


func _initialize() -> void:
	call_deferred("_check")


func _check() -> void:
	var scene := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	root.add_child(scene)
	var grid: HexagonalRidgeHexGrid = scene.terrain
	scene.shoreline_mode = 0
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

	_check_arcs(scene, grid, coast)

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


func _check_arcs(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	var original: Mesh = grid.get_node("WaterSurface").mesh
	var divisions := grid.get_divisions()
	scene.shoreline_mode = 1
	for trim in [0.25, 0.33, 0.40]:
		scene.corner_trim = trim
		var targets := Shoreline.arcs(scene.outlines, divisions, trim)
		var samples := PackedVector3Array()
		for i in coast.size() - 1:
			for j in divisions:
				var p := coast[i].lerp(coast[i + 1], float(j) / divisions)
				samples.append(Vector3(p.x, 0, p.y))
		samples.append(Vector3(coast[-1].x, 0, coast[-1].y))
		var curve := Shoreline.deform(samples, targets)
		# The middle two subdivisions span the straight part on interior edges.
		for edge in range(1, coast.size() - 2):
			var start := edge * divisions
			var length := coast[edge].distance_to(coast[edge + 1])
			var straight := curve[start + 2].distance_to(curve[start + 4])
			assert(is_equal_approx(straight / length, 1.0 - 2.0 * trim))
		assert(curve[0] == samples[0] and curve[-1] == samples[-1])
		var land := PackedVector3Array()
		assert(scene._land.size() == 14)
		for tile: MeshInstance3D in scene._land:
			var vertices: PackedVector3Array = tile.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
			land.append_array(vertices)
			_check_winding(scene._land[tile].get_vertices(), vertices)
		var ocean: Mesh = grid.get_node("WaterSurface").mesh
		var sea: PackedVector3Array = ocean.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		_check_winding(scene._water, sea)
		for surface in [land, sea, scene.banks.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]]:
			var present := {}
			for vertex: Vector3 in surface:
				present[Shoreline.key(vertex)] = true
			for point in curve:
				assert(present.has(Shoreline.key(point)), str(point))
		for i in curve.size() - 1:
			var a := Vector2(curve[i].x, curve[i].z)
			var b := Vector2(curve[i + 1].x, curve[i + 1].z)
			assert(a.distance_to(b) > 0.001)
			for j in range(i + 2, curve.size() - 1):
				var c := Vector2(curve[j].x, curve[j].z)
				var d := Vector2(curve[j + 1].x, curve[j + 1].z)
				assert(Geometry2D.segment_intersects_segment(a, b, c, d) == null)
		assert(grid.get_water_feature_preview() == water and grid.get_drainage_preview() == drainage)
	scene.shoreline_mode = 0
	assert(grid.get_node("WaterSurface").mesh == original)
	for tile: MeshInstance3D in scene._land:
		assert(tile.mesh == scene._land[tile])
	print("Caribbean B2 passed: shared samples, no crossings, baseline restored")


func _check_winding(before: PackedVector3Array, after: PackedVector3Array) -> void:
	for i in range(0, before.size(), 3):
		var a := (before[i + 1] - before[i]).cross(before[i + 2] - before[i])
		var b := (after[i + 1] - after[i]).cross(after[i + 2] - after[i])
		assert(a.y * b.y > 0.0)
