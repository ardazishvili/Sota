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

	_check_previews(scene, grid, coast)
	_check_profiles(scene, grid, coast)
	assert(scene.beach_width(5.2) > scene.beach_width(8.7))
	assert(scene.beach_width(7.3) < 0.05 and scene.beach_width(8.7) > 0.5)

	# Add a single isolated inland tile only to the fixture.
	var rows: Array = scene.ROWS.duplicate()
	rows[3] = "PPPPWPPPPP"
	grid.set_biomes("".join(rows), scene.RINGS)
	water = grid.get_water_feature_preview()
	var paths := Shoreline.trace(grid.get_biome_preview_tiles(), water.shorelines)
	assert(water.bodies.size() == 2 and water.shorelines.size() == 64)
	assert(paths.size() == 2 and paths[0] == coast)
	assert(paths[1].size() == 7 and paths[1][0] == paths[1][-1])
	var loop := Shoreline.chaikin(paths[1], 6)
	assert(loop[0].is_equal_approx(loop[-1]))
	var center := (loop[0] + loop[18]) * 0.5
	var level := 0.25
	var strip := Shoreline.slope(loop, level, center)
	assert(strip.size() == 216)
	assert(strip[0] == strip[-5] and strip[5] == strip[-4])
	_check_strip(strip, level)
	assert(Shoreline.height(0.3, 0.4, level, 0.5) > Shoreline.height(0.05, 0.4, level, 0.5))
	print("Caribbean B1 passed: 26 open edges, 6 closed lake edges")
	quit()


func _check_previews(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	scene.displacement = 0.0
	var baseline: Dictionary = scene.preview_targets()
	for amplitude in [0.0, 0.03, 0.035]:
		scene.displacement = amplitude
		_check_geometry(scene, grid, coast, grid.get_divisions())
		assert(grid.get_water_feature_preview() == water)
		assert(grid.get_drainage_preview() == drainage)
	assert(scene.preview_targets() != baseline)
	var inlet := PackedVector2Array([Vector2.ZERO, Vector2.RIGHT, Vector2(1, 0.1), Vector2(0, 0.1), Vector2(-1, 0.1)])
	assert(Shoreline.clearance(inlet, 0, 1) == 0.0)
	print("B6 passed: pinned endpoints, shared samples, unchanged hydrology")


func _check_geometry(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array, divisions: int) -> void:
	var targets: Dictionary = scene.preview_targets()
	var samples := PackedVector3Array()
	for i in coast.size() - 1:
		for j in divisions:
			var p := coast[i].lerp(coast[i + 1], float(j) / divisions)
			samples.append(Vector3(p.x, 0, p.y))
	samples.append(Vector3(coast[-1].x, 0, coast[-1].y))
	var curve := Shoreline.deform(samples, targets)
	assert(curve[0] == samples[0] and curve[-1] == samples[-1])
	var land := PackedVector3Array()
	assert(scene._land.size() == 86)
	for tile: MeshInstance3D in scene._land:
		var vertices: PackedVector3Array = tile.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		land.append_array(vertices)
		_check_winding(scene._land[tile].get_vertices(), vertices)
	var ocean: Mesh = grid.get_node("WaterSurface").mesh
	var sea: PackedVector3Array = ocean.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	_check_strip(scene.banks.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX], sea[0].y)
	_check_winding(scene._water, sea)
	for surface in [land, sea, scene.banks.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]]:
		var present := {}
		for vertex: Vector3 in surface:
			if is_zero_approx(vertex.y - sea[0].y):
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


func _check_strip(strip: PackedVector3Array, level: float) -> void:
	for i in range(0, strip.size(), 3):
		var a := strip[i]
		var b := strip[i + 1]
		var c := strip[i + 2]
		assert((b - a).cross(c - a).y < 0.0)
		assert(is_equal_approx(maxf(a.y, maxf(b.y, c.y)), level))
		assert(minf(a.y, minf(b.y, c.y)) < level)


func _check_profiles(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	scene.displacement = 0.03
	var peaks := []
	var default_height: float = scene.cliff_height
	scene.cliff_height = 0.89
	_check_geometry(scene, grid, coast, grid.get_divisions())
	scene.cliff_height = default_height
	for profile in [scene.Profile.SAND, scene.Profile.ROCK, scene.Profile.MIXED]:
		scene.profile = profile
		_check_geometry(scene, grid, coast, grid.get_divisions())
		var heights := {}
		var normals := {}
		var peak := 0.0
		for tile: MeshInstance3D in scene._land:
			var surface := tile.mesh.surface_get_arrays(0)
			var vertices: PackedVector3Array = surface[Mesh.ARRAY_VERTEX]
			for i in vertices.size():
				var p := vertices[i]
				var id := Shoreline.key(p)
				var normal: Vector3 = surface[Mesh.ARRAY_NORMAL][i]
				assert(normal.is_finite() and normal.y > 0.0)
				if heights.has(id):
					assert(normal.is_equal_approx(normals[id]))
					assert(absf(heights[id] - p.y) < 0.0001)
				heights[id] = p.y
				normals[id] = normal
				if surface[Mesh.ARRAY_TEX_UV][i].x < 0.26 and absf(p.x - 7.24) < 0.25:
					peak = maxf(peak, p.y)
		peaks.append(peak)
		assert(grid.get_water_feature_preview() == water)
		assert(grid.get_drainage_preview() == drainage)
	assert(peaks[2] > peaks[0] + 0.35 and peaks[1] >= peaks[2])
	assert(scene.rock_weight(Vector2(5.2, 5.0)) == 0.0)
	assert(scene.rock_weight(Vector2(8.7, 6.5)) == 0.0)
	print("B9 profile peaks near headland (sand, rock, mixed): ", peaks)
