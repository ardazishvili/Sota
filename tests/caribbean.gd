# Run with Godot --headless --path project --script ../tests/caribbean.gd
extends SceneTree

const Shoreline := preload("res://demo_terrain/caribbean/shoreline.gd")


func _initialize() -> void:
	call_deferred("_check")


func _check() -> void:
	var comparison := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	root.add_child(comparison)
	var grids := comparison.find_children("Grid*", "Node3D", false, false)
	assert(grids.size() == 6)
	var scene := grids[0]
	for i in grids.size():
		var variant := grids[i]
		assert(variant.shoreline_mode == i)
		assert(variant.get_node("Caption").text.begins_with(str(i + 1) + " "))
		assert(variant.outlines == scene.outlines)
		assert(variant.terrain.get_water_feature_preview() == scene.terrain.get_water_feature_preview())
		if i > 0:
			assert(variant.banks.material_override != scene.banks.material_override)
			assert(variant.terrain != scene.terrain)
	print("Caribbean comparison passed: six numbered grids")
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

	_check_previews(scene, grid, coast)

	# Add a single isolated inland tile only to the fixture.
	var rows: Array = scene.ROWS.duplicate()
	rows[3] = "PPPPWPPPPP"
	grid.set_biomes("".join(rows), scene.RINGS)
	water = grid.get_water_feature_preview()
	var paths := Shoreline.trace(grid.get_biome_preview_tiles(), water.shorelines)
	assert(water.bodies.size() == 2 and water.shorelines.size() == 64)
	assert(paths.size() == 2 and paths[0] == coast)
	assert(paths[1].size() == 7 and paths[1][0] == paths[1][-1])
	_check_shrinkage(paths[1])
	_check_spline(coast, paths[1])
	_check_field(coast, paths[1])
	print("Caribbean B1 passed: 26 open edges, 6 closed lake edges")
	quit()


func _check_previews(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	var original: Mesh = grid.get_node("WaterSurface").mesh
	var divisions := grid.get_divisions()
	for mode in [1, 2, 3, 4, 5]:
		scene.shoreline_mode = mode
		for trim in [0.25, 0.33, 0.40] if mode == 1 else [0.33]:
			scene.corner_trim = trim
			_check_geometry(scene, grid, coast, divisions)
			assert(grid.get_water_feature_preview() == water)
			assert(grid.get_drainage_preview() == drainage)
	scene.shoreline_mode = 0
	assert(grid.get_node("WaterSurface").mesh == original)
	for tile: MeshInstance3D in scene._land:
		assert(tile.mesh == scene._land[tile])
	print("Caribbean previews passed: shared samples, no crossings, baseline restored")


func _check_geometry(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array, divisions: int) -> void:
	var targets: Dictionary = scene.preview_targets()
	var samples := PackedVector3Array()
	for i in coast.size() - 1:
		for j in divisions:
			var p := coast[i].lerp(coast[i + 1], float(j) / divisions)
			samples.append(Vector3(p.x, 0, p.y))
	samples.append(Vector3(coast[-1].x, 0, coast[-1].y))
	var curve := Shoreline.deform(samples, targets)
	# The middle two subdivisions span the straight part on interior edges.
	if scene.shoreline_mode == 1:
		for edge in range(1, coast.size() - 2):
			var start := edge * divisions
			var length := coast[edge].distance_to(coast[edge + 1])
			var straight := curve[start + 2].distance_to(curve[start + 4])
			assert(is_equal_approx(straight / length, 1.0 - 2.0 * scene.corner_trim))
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


func _check_winding(before: PackedVector3Array, after: PackedVector3Array) -> void:
	for i in range(0, before.size(), 3):
		var a := (before[i + 1] - before[i]).cross(before[i + 2] - before[i])
		var b := (after[i + 1] - after[i]).cross(after[i + 2] - after[i])
		assert(a.y * b.y > 0.0)


func _area(path: PackedVector2Array) -> float:
	var area := 0.0
	for i in path.size():
		area += path[i - 1].cross(path[i])
	return absf(area) * 0.5


func _check_shrinkage(island: PackedVector2Array) -> void:
	# Same one-hex footprint, with one side attached to the mainland.
	var peninsula := island.slice(0, -1)
	for passes in [1, 2]:
		var loop := Shoreline.chaikin(island, 6, passes)
		var cape := Shoreline.chaikin(peninsula, 6, passes)
		assert(loop[0].is_equal_approx(loop[-1]))
		assert(cape[0] == peninsula[0] and cape[-1] == peninsula[-1])
		var island_loss := 1.0 - _area(loop) / _area(island)
		var cape_loss := 1.0 - _area(cape) / _area(peninsula)
		assert(island_loss > cape_loss and cape_loss > 0.0)
		print("B3 ×%d area loss: island %.2f%%, peninsula %.2f%%" % [
			passes, island_loss * 100, cape_loss * 100])


func _check_spline(coast: PackedVector2Array, lake: PackedVector2Array) -> void:
	# Moving the loop seam must produce the same closing segment.
	var rotated := lake.slice(1)
	rotated.append(lake[1])
	var loop := Shoreline.catmull_rom(lake, 6)
	var shifted := Shoreline.catmull_rom(rotated, 6)
	assert(loop[0] == loop[-1])
	for i in shifted.size() - 1:
		assert(shifted[i].is_equal_approx(loop[(i + 6) % (loop.size() - 1)]))
	var maximum := 0.0
	for path: PackedVector2Array in [coast, lake]:
		var curve := Shoreline.catmull_rom(path, 6)
		for edge in path.size() - 1:
			var a := path[edge]
			var b := path[edge + 1]
			assert(curve[edge * 6] == a)
			for j in 6:
				var p := curve[edge * 6 + j]
				var closest := Geometry2D.get_closest_point_to_segment(p, a, b)
				maximum = maxf(maximum, p.distance_to(closest))
	assert(maximum > 0 and maximum < 0.06)
	print("B4 maximum sampled deviation from a native edge: %.5f" % maximum)


func _check_field(coast: PackedVector2Array, lake: PackedVector2Array) -> void:
	for path: PackedVector2Array in [coast, lake]:
		var curve := Shoreline.smooth_field(path, 6)
		var reversed := path.duplicate()
		reversed.reverse()
		var backwards := Shoreline.smooth_field(reversed, 6)
		var maximum := 0.0
		for i in curve.size():
			assert(curve[i].distance_to(backwards[-1 - i]) < 0.00001)
			if i % 6 == 0:
				maximum = maxf(maximum, curve[i].distance_to(path[i / 6]))
		assert(maximum > 0.01 and maximum <= 0.06001)
		if path[0] == path[-1]:
			assert(curve[0] == curve[-1])
		else:
			assert(curve[0] == path[0] and curve[-1] == path[-1])
		print("B5 maximum corner displacement: %.5f" % maximum)
