# Run with Godot --headless --path project --script ../tests/caribbean.gd
extends SceneTree



func _initialize() -> void:
	call_deferred("_check")


func _check() -> void:
	_check_models()
	_check_native_shoreline()
	var scene := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	scene.layout = scene.Layout.AUTHORED
	scene.shoreline_seed = 202
	scene.use_shoreline_seed = true
	scene.water_seed = 202
	scene.minimum_cliff_length = 1
	scene.maximum_cliff_length = 3
	root.add_child(scene)
	var grid: HexagonalRidgeHexGrid = scene.terrain
	var tiles := grid.get_biome_preview_tiles()
	var water := grid.get_water_feature_preview()
	var coast: PackedVector2Array = scene.outlines[0]
	assert(water.bodies.size() == 1 and water.bodies[0].ocean)
	assert(water.bodies[0].tiles.size() == 41 and water.shorelines.size() == 52)
	assert(scene.outlines.size() == 1 and coast.size() == 27 and coast[0] != coast[-1])
	assert(grid.get_shoreline_paths() == SotaShoreline.trace(tiles, water.shorelines))
	for endpoint: Vector2 in [coast[0], coast[-1]]:
		var count := 0
		for tile: Array in tiles:
			for corner: Vector3 in tile[1]:
				if SotaShoreline.key(corner) == Vector2i((endpoint * 10000.0).round()):
					count += 1
		assert(count == 2) # The third incident tile lies outside the map.

	assert(scene._land.size() == 86)
	_check_seabed(grid.get_node("WaterSurface").mesh, true)
	_check_seafloor(scene)
	_check_mooring(scene)
	_check_sea_fixture(scene)
	_check_segments()
	_check_previews(scene, grid, coast)
	_check_profiles(scene, grid, coast)
	_check_generated(scene, grid, coast)
	assert(scene._profile.shore(Vector2(5.2, 5.0)).x > scene._profile.shore(Vector2(8.7, 5.0)).x)
	assert(scene._profile.shore(Vector2(7.3, 5.0)).x < 0.05 and scene._profile.shore(Vector2(8.7, 5.0)).x > 0.5)

	# Add a single isolated inland tile only to the fixture.
	var rows: Array = scene.ROWS.duplicate()
	rows[3] = "PPPPWPPPPP"
	grid.set_biomes("".join(rows), scene.RINGS)
	water = grid.get_water_feature_preview()
	var paths := SotaShoreline.trace(grid.get_biome_preview_tiles(), water.shorelines)
	assert(grid.get_shoreline_paths() == paths)
	assert(water.bodies.size() == 2 and water.shorelines.size() == 64)
	assert(paths.size() == 2 and paths[0] == coast)
	assert(paths[1].size() == 7 and paths[1][0] == paths[1][-1])
	var loop := SotaShoreline.chaikin(paths[1], 6)
	assert(loop[0].is_equal_approx(loop[-1]))
	var center := (loop[0] + loop[18]) * 0.5
	var level := 0.25
	var strip := SotaShoreline.slope(loop, level, center)
	assert(strip.size() == 216)
	assert(strip[0] == strip[-5] and strip[5] == strip[-4])
	_check_strip(strip, level)
	assert(SotaShoreline.height(0.3, 0.4, level, 0.5) > SotaShoreline.height(0.05, 0.4, level, 0.5))
	print("Caribbean B1 passed: 26 open edges, 6 closed lake edges")
	quit()


func _check_models() -> void:
	var models := preload("res://assets/caribbean/models.gd")
	var scenes := [models.SKIFF, models.BEACHED_SKIFF]
	scenes.append_array(models.PALMS)
	for group: Array in models.FLORA.values():
		scenes.append_array(group)
	assert(scenes.size() == 26)
	var seen := {}
	for scene: PackedScene in scenes:
		assert(not seen.has(scene.resource_path))
		seen[scene.resource_path] = true
		var root_node := scene.instantiate() as Node3D
		assert(root_node.transform.is_equal_approx(Transform3D.IDENTITY))
		assert(root_node.get_child_count() == 1)
		var part := root_node.get_child(0) as MeshInstance3D
		assert(part.transform.is_equal_approx(Transform3D.IDENTITY), scene.resource_path)
		var mesh := part.mesh as ArrayMesh
		assert(mesh.get_surface_count() == 1)
		var arrays := mesh.surface_get_arrays(0)
		var count: int = arrays[Mesh.ARRAY_VERTEX].size()
		assert(count > 0 and arrays[Mesh.ARRAY_NORMAL].size() == count)
		assert(arrays[Mesh.ARRAY_COLOR].size() == count)
		var material := mesh.surface_get_material(0) as BaseMaterial3D
		assert(material.vertex_color_use_as_albedo and not material.vertex_color_is_srgb)
		root_node.free()
	print("Caribbean models passed: ", scenes.size(), " imported meshes")


func _check_native_shoreline() -> void:
	var a := Vector3.ZERO
	var b := Vector3.RIGHT
	var c := Vector3.BACK
	var tiles := [
		[0, PackedVector3Array([a, b, c])],
		[1, PackedVector3Array([b + Vector3.RIGHT * 0.00001, a])],
		[1, PackedVector3Array([b, c])],
		[1, PackedVector3Array([c, a])],
	]
	assert(SotaShoreline.trace(tiles, PackedInt32Array()).is_empty())
	var open := SotaShoreline.trace(tiles, PackedInt32Array([0, 1, 0, 2]))
	assert(open == [PackedVector2Array([Vector2.ZERO, Vector2.RIGHT, Vector2.DOWN])])
	var closed := SotaShoreline.trace(tiles, PackedInt32Array([0, 1, 0, 2, 0, 3]))
	assert(closed == [PackedVector2Array([Vector2.ZERO, Vector2.DOWN, Vector2.RIGHT, Vector2.ZERO])])
	var targets := {}
	var samples := SotaShoreline.sample_coast(closed[0], 6, 0.1, targets)
	assert(samples.size() == 19 and samples[0] == samples[-1])
	assert(targets.size() == 18 and targets[SotaShoreline.key(a)] == samples[0])
	var fan := SotaShoreline.water_fan(PackedVector3Array([c, a, b]), 6)
	var moved := SotaShoreline.deform(fan, targets)
	assert(fan[1] == a and moved[1] == Vector3(samples[0].x, 0.0, samples[0].y))
	var rings := SotaShoreline.water_rings(moved, 2)
	assert(rings.size() == 54 and rings[4] == moved[1] and rings[5] == moved[2])


func _check_previews(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	scene.displacement = 0.0
	var baseline: Dictionary = scene.targets
	for amplitude in [0.0, 0.03, 0.035]:
		scene.displacement = amplitude
		_check_geometry(scene, grid, coast, grid.get_divisions())
		assert(grid.get_water_feature_preview() == water)
		assert(grid.get_drainage_preview() == drainage)
	assert(scene.targets != baseline)
	var inlet := PackedVector2Array([Vector2.ZERO, Vector2.RIGHT, Vector2(1, 0.1), Vector2(0, 0.1), Vector2(-1, 0.1)])
	assert(SotaShoreline.clearance(inlet, 0, 1) == 0.0)
	print("B6 passed: pinned endpoints, shared samples, unchanged hydrology")


func _check_geometry(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array, divisions: int) -> void:
	var targets: Dictionary = scene.targets
	var samples := PackedVector3Array()
	for i in coast.size() - 1:
		for j in divisions:
			var p := coast[i].lerp(coast[i + 1], float(j) / divisions)
			samples.append(Vector3(p.x, 0, p.y))
	samples.append(Vector3(coast[-1].x, 0, coast[-1].y))
	var curve := SotaShoreline.deform(samples, targets)
	var closed := coast[0] == coast[-1]
	if closed:
		assert(curve[0] == curve[-1])
	else:
		assert(curve[0] == samples[0] and curve[-1] == samples[-1])
	var land := PackedVector3Array()
	for tile: MeshInstance3D in scene._land:
		var vertices: PackedVector3Array = tile.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		land.append_array(vertices)
		_check_winding(scene._land[tile].get_vertices(), vertices)
	var ocean: Mesh = grid.get_node("WaterSurface").mesh
	var water := ocean.surface_get_arrays(0)
	var sea: PackedVector3Array = water[Mesh.ARRAY_VERTEX]
	var banks: Array = scene.banks.mesh.surface_get_arrays(0)
	_check_strip(banks[Mesh.ARRAY_VERTEX], sea[0].y)
	var deformed := SotaShoreline.deform(scene._water, targets)
	_check_winding(scene._water, deformed)
	_check_winding(deformed, sea, 11)
	_check_depth(scene, water, banks)
	for surface in [land, sea, banks[Mesh.ARRAY_VERTEX]]:
		var edges := {}
		for i in range(0, surface.size(), 3):
			for j in 3:
				var a: Vector3 = surface[i + j]
				var b: Vector3 = surface[i + (j + 1) % 3]
				if is_zero_approx(a.y - sea[0].y) and is_zero_approx(b.y - sea[0].y):
					var edge := _edge_key(a, b)
					edges[edge] = edges.get(edge, 0) + 1
		for i in curve.size() - 1:
			assert(edges.get(_edge_key(curve[i], curve[i + 1]), 0) == 1, str(curve[i]))
	for i in curve.size() - 1:
		var a := Vector2(curve[i].x, curve[i].z)
		var b := Vector2(curve[i + 1].x, curve[i + 1].z)
		assert(a.distance_to(b) > 0.001)
		for j in range(i + 2, curve.size() - 1):
			if closed and i == 0 and j == curve.size() - 2:
				continue
			var c := Vector2(curve[j].x, curve[j].z)
			var d := Vector2(curve[j + 1].x, curve[j + 1].z)
			assert(Geometry2D.segment_intersects_segment(a, b, c, d) == null)


func _check_depth(scene, water: Array, banks: Array) -> void:
	var sea: PackedVector3Array = water[Mesh.ARRAY_VERTEX]
	var uv: PackedVector2Array = water[Mesh.ARRAY_TEX_UV]
	var rock: PackedVector2Array = water[Mesh.ARRAY_TEX_UV2]
	assert(uv.size() == sea.size() and rock.size() == sea.size())
	var waterline := {}
	var strip: PackedVector3Array = banks[Mesh.ARRAY_VERTEX]
	for i in strip.size():
		if is_equal_approx(strip[i].y, sea[0].y):
			waterline[SotaShoreline.key(strip[i])] = banks[Mesh.ARRAY_TEX_UV2][i].x
	var matched := {}
	var deepest := 0.0
	var distances := {}
	for i in sea.size():
		var p := Vector2(sea[i].x, sea[i].z)
		if not distances.has(p):
			var nearest := INF
			for curve: Curve2D in scene._profile.curves():
				nearest = minf(nearest, p.distance_to(curve.get_closest_point(p)))
			distances[p] = nearest
		var distance: float = distances[p]
		assert(absf(uv[i].y - distance) < 0.001)
		assert(absf(uv[i].x + SotaShoreline.height(-distance, 0.0, 0.0, 0.0)) < 0.001)
		var weight := rock[i].x
		assert(weight >= 0.0 and weight <= 1.0)
		if distance < 0.001:
			var key := SotaShoreline.key(sea[i])
			if waterline.has(key):
				assert(is_equal_approx(weight, waterline[key]), str(p))
				matched[key] = true
		elif distance > 0.6:
			assert(weight == 0.0)
		elif distance <= 0.5 and scene.layout == scene.Layout.AUTHORED:
			if scene.profile == scene.Profile.ROCK:
				assert(weight == 1.0)
			elif scene.profile == scene.Profile.SAND:
				assert(weight == 0.0)
		deepest = maxf(deepest, uv[i].x)
	assert(not waterline.is_empty() and matched.size() == waterline.size())
	if scene._profile.curves().size() == 1:
		assert(deepest > 0.94) # The island fixture shortens the offshore reach.


func _check_seabed(mesh: Mesh, expect_relief: bool) -> void:
	var water := mesh.surface_get_arrays(0)
	var sea: PackedVector3Array = water[Mesh.ARRAY_VERTEX]
	var uv: PackedVector2Array = water[Mesh.ARRAY_TEX_UV]
	var uv2: PackedVector2Array = water[Mesh.ARRAY_TEX_UV2]
	var colors: PackedColorArray = water[Mesh.ARRAY_COLOR]
	assert(colors.size() == sea.size())
	var samples := {}
	var shallowest_offset := 0.0
	var deepest_offset := 0.0
	var reef := 0.0
	var sandbank := 0.0
	for i in sea.size():
		var depth := uv2[i].y
		var features := colors[i]
		assert(depth >= 0.0)
		if uv[i].y <= 0.3:
			assert(is_equal_approx(depth, uv[i].x))
		var sample := Vector3(depth, features.r, features.g)
		if samples.has(sea[i]):
			assert(samples[sea[i]] == sample)
			continue
		samples[sea[i]] = sample
		var offset := depth - uv[i].x
		shallowest_offset = minf(shallowest_offset, offset)
		deepest_offset = maxf(deepest_offset, offset)
		reef = maxf(reef, features.r)
		sandbank = maxf(sandbank, features.g)
	if expect_relief:
		assert(shallowest_offset < -0.10 and deepest_offset > 0.10)
		assert(reef > 0.35 and sandbank > 0.35)


func _check_seafloor(scene) -> void:
	var ocean: MeshInstance3D = scene.terrain.get_node("WaterSurface")
	var floor_node: MeshInstance3D = scene._seafloor
	assert(floor_node.is_visible_in_tree())
	assert(floor_node.global_transform.is_equal_approx(ocean.global_transform))
	var mesh: ArrayMesh = floor_node.mesh
	assert(mesh.get_surface_count() == 1)
	assert(mesh.surface_get_primitive_type(0) == Mesh.PRIMITIVE_TRIANGLES)
	var water := ocean.mesh.surface_get_arrays(0)
	var bed := mesh.surface_get_arrays(0)
	var sea: PackedVector3Array = water[Mesh.ARRAY_VERTEX]
	var vertices: PackedVector3Array = bed[Mesh.ARRAY_VERTEX]
	var profiles: PackedVector2Array = water[Mesh.ARRAY_TEX_UV2]
	assert(vertices.size() == sea.size())
	assert(bed[Mesh.ARRAY_INDEX] == water[Mesh.ARRAY_INDEX])
	assert(bed[Mesh.ARRAY_COLOR] == water[Mesh.ARRAY_COLOR])
	# Matching triangle footprints preserve the inlet and the holes around land.
	for i in sea.size():
		assert(vertices[i].x == sea[i].x and vertices[i].z == sea[i].z)
		assert(is_equal_approx(vertices[i].y, sea[i].y - profiles[i].y))


func _edge_key(a: Vector3, b: Vector3) -> Vector4i:
	var p := SotaShoreline.key(a)
	var q := SotaShoreline.key(b)
	return Vector4i(p.x, p.y, q.x, q.y) if p < q else Vector4i(q.x, q.y, p.x, p.y)


func _check_winding(before: PackedVector3Array, after: PackedVector3Array, subdivisions := 1) -> void:
	assert(after.size() == before.size() * subdivisions)
	for i in range(0, before.size(), 3):
		var a := (before[i + 1] - before[i]).cross(before[i + 2] - before[i])
		var area := 0.0
		for child in subdivisions:
			var j := i * subdivisions + child * 3
			var b := (after[j + 1] - after[j]).cross(after[j + 2] - after[j])
			assert(a.y * b.y > 0.0)
			area += b.y
		if subdivisions > 1:
			assert(is_equal_approx(a.y, area))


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
		assert((scene._spray.mesh == null) == (profile == scene.Profile.SAND))
		_check_geometry(scene, grid, coast, grid.get_divisions())
		if profile != scene.Profile.ROCK:
			_check_palms(scene)
			_check_landing(scene)
		else:
			assert(not scene._beached.visible)
			assert(not scene._ocean_material.get_shader_parameter("has_landing"))
		var heights := {}
		var normals := {}
		var peak := 0.0
		for tile: MeshInstance3D in scene._land:
			var surface := tile.mesh.surface_get_arrays(0)
			var vertices: PackedVector3Array = surface[Mesh.ARRAY_VERTEX]
			for i in vertices.size():
				var p := vertices[i]
				var id := SotaShoreline.key(p)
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
	assert(scene._profile.shore(Vector2(5.2, 5.0)).y == 0.0)
	assert(scene._profile.shore(Vector2(8.7, 6.5)).y == 0.0)
	print("B9 profile peaks near headland (sand, rock, mixed): ", peaks)


func _check_palms(scene) -> void:
	var palms: Node3D = scene._palms
	assert(palms.get_child_count() >= 3)
	var level: float = scene._water[0].y
	var heights := {}
	var shapes := {}
	for palm: MeshInstance3D in palms.get_children():
		assert(palm.is_visible_in_tree() and palm.position.y > level)
		assert(_grounded(scene, palm.position, 0.65), str(palm.position))
		var size := palm.mesh.get_aabb().size
		assert(size.y > 0.0)
		heights[size.y] = true
		shapes[size / size.y] = true
	assert(heights.size() > 1 and shapes.size() > 1)

	var transforms := _palm_transforms(palms)
	scene.palms_enabled = false
	for palm: MeshInstance3D in palms.get_children():
		assert(not palm.is_visible_in_tree())
	scene.palms_enabled = true
	assert(_palm_transforms(palms) == transforms)

	var original_scale: float = scene.palm_scale
	scene.palm_scale = original_scale * 0.75
	for i in transforms.size():
		var tree: MeshInstance3D = palms.get_child(i)
		assert(tree.position == transforms[i].origin)
		assert(tree.scale.is_equal_approx(transforms[i].basis.get_scale() * 0.75))
	scene.palm_scale = original_scale


func _palm_transforms(palms: Node3D) -> Array[Transform3D]:
	var transforms: Array[Transform3D] = []
	for palm: MeshInstance3D in palms.get_children():
		transforms.append(palm.transform)
	return transforms


func _grounded(scene, base: Vector3, minimum_normal_y := 0.0) -> bool:
	for tile: MeshInstance3D in scene._land:
		if not tile.mesh.get_aabb().grow(0.001).has_point(base):
			continue
		var vertices: PackedVector3Array = tile.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		for i in range(0, vertices.size(), 3):
			var a := vertices[i]
			var b := vertices[i + 1]
			var c := vertices[i + 2]
			var hit: Variant = Geometry3D.ray_intersects_triangle(base + Vector3.UP, Vector3.DOWN, a, b, c)
			if hit != null and hit.distance_to(base) < 0.0001:
				if absf((b - a).cross(c - a).normalized().y) >= minimum_normal_y:
					return true
	return false


func _vegetation_transforms(scene, check_ground := false) -> Dictionary:
	var batches := {}
	var counts := {}
	var scales := {}
	var level: float = scene._water[0].y
	for batch: MultiMeshInstance3D in scene._vegetation.get_children():
		var instances := batch.multimesh
		assert(batch.is_visible_in_tree() and instances.mesh != null)
		var species := String(batch.name)
		while species.right(1).is_valid_int():
			species = species.left(-1)
		counts[species] = counts.get(species, 0) + instances.instance_count
		var transforms: Array[Transform3D] = []
		for i in instances.instance_count:
			var transform: Transform3D = scene._placements[batch.name][i]
			# The headless dummy renderer returns identity for every instance.
			if DisplayServer.get_name() != "headless":
				assert(instances.get_instance_transform(i).is_equal_approx(transform))
			transforms.append(transform)
			if species == "Tree":
				scales[transform.basis.get_scale().y] = true
			if check_ground and i % maxi(1, instances.instance_count / 12) == 0:
				var base := transform.origin
				assert(base.y > level and _grounded(scene, base), str(base))
				if species == "Mangrove":
					assert(scene._profile.sheltered(Vector2(base.x, base.z)))
		batches[batch.name] = transforms
	assert(counts.get("Tree", 0) > 10 and counts.get("Shrub", 0) > 0)
	assert(scales.size() > 1 and counts.get("Banana", 0) > 0)
	if scene.layout == scene.Layout.AUTHORED:
		assert(counts.get("Mangrove", 0) > 0)
	return batches


func _check_beach_vegetation(scene) -> void:
	# Plant sites are centroids of the rendered triangles. Measure the signed
	# distance behind the dry sand using the same UVs as the ground shader.
	var margins := {}
	for tile: MeshInstance3D in scene._land:
		var surface := tile.mesh.surface_get_arrays(0)
		var vertices: PackedVector3Array = surface[Mesh.ARRAY_VERTEX]
		var uv: PackedVector2Array = surface[Mesh.ARRAY_TEX_UV]
		for i in range(0, vertices.size(), 3):
			var center := (vertices[i] + vertices[i + 1] + vertices[i + 2]) / 3.0
			var beach := (uv[i] + uv[i + 1] + uv[i + 2]) / 3.0
			margins[center] = beach.x - beach.y

	var counts := {}
	for batch: MultiMeshInstance3D in scene._vegetation.get_children():
		var kind := String(batch.name).left(-1)
		if kind == "Mangrove":
			continue
		var instances := batch.multimesh
		counts[kind] = counts.get(kind, 0) + instances.instance_count
		for i in instances.instance_count:
			var base: Vector3 = scene._placements[batch.name][i].origin
			assert(margins.has(base), str(base))
			var margin: float = margins[base]
			match kind:
				"Tree":
					assert(margin >= 0.35)
				"Shrub", "Banana":
					assert(margin >= 0.12)
				"Grass":
					assert(margin >= -0.035 and margin <= 0.34)
				"Frond":
					assert(margin >= -0.20 and margin <= 0.12)
	assert(counts.get("Grass", 0) > 0 and counts.get("Frond", 0) > 0)


func _check_segments() -> void:
	var playa := Vector2(2, 8)
	var cliff := Vector2(1, 3)
	var width := Vector2(0.3, 1.0)
	var height := Vector2(0.4, 0.9)
	var scores := PackedFloat32Array()
	for i in 192:
		scores.append(sin(TAU * (i + 0.5) / 192.0))
	for closed: bool in [false, true]:
		var layout := CoastalSegments.new()
		layout.generate(32.0, closed, 202, playa, cliff, width, height, 0.3, scores, 0.0)
		var original := layout.runs.duplicate(true)
		assert(original.size() >= 2)
		var end := 0.0
		for i in original.size():
			var run: Dictionary = original[i]
			var limits := cliff if run.rock else playa
			assert(is_equal_approx(run.start, end))
			assert(run.length >= limits.x - 0.00001 and run.length <= limits.y + 0.00001)
			if i > 0:
				assert(run.rock != original[i - 1].rock)
				var blend := layout.sample(layout.phase + end)
				assert(blend.y > 0.0 and blend.y < 1.0)
			var middle := layout.sample(layout.phase + end + run.length * 0.5)
			if run.rock:
				assert(middle.y == 1.0 and is_equal_approx(middle.z, run.height))
				assert(run.height >= height.x - 0.00001 and run.height <= height.y + 0.00001)
			else:
				assert(middle.y == 0.0 and is_equal_approx(middle.x, run.width))
				assert(run.width >= width.x - 0.00001 and run.width <= width.y + 0.00001)
			end += run.length
		assert(is_equal_approx(end, 32.0))
		if closed:
			assert(original[0].rock != original[-1].rock)
			var seam := layout.sample(layout.phase)
			assert(seam.y > 0.0 and seam.y < 1.0)
			for offset: float in [-0.05, 0.0, 0.05]:
				assert(layout.sample(offset).is_equal_approx(layout.sample(32.0 + offset)))
		else:
			assert(layout.sample(0.0).y == float(original[0].rock))
			assert(layout.sample(32.0).y == float(original[-1].rock))

		layout.generate(32.0, closed, 202, playa, cliff, width, height, 0.3, scores, 0.0)
		assert(layout.runs == original)
		layout.generate(32.0, closed, 203, playa, cliff, width, height, 0.3, scores, 0.0)
		assert(layout.runs != original)
		layout.generate(0.5, closed, 202, playa, cliff, width, height, 0.3, scores.slice(0, 3), 1.0)
		assert(layout.fallback and layout.runs.size() == 1 and layout.runs[0].rock)
		assert(layout.runs[0].start == 0.0 and layout.runs[0].length == 0.5)
		assert(layout.sample(0.0).is_equal_approx(layout.sample(0.5)))
		layout.generate(0.3, closed, 202, Vector2(0.1, 0.1), Vector2(0.2, 0.2),
				width, height, 0.3, scores.slice(0, 2), 0.0)
		assert(not layout.fallback and layout.runs.size() == 2)


func _check_generated(scene, grid: HexagonalRidgeHexGrid, coast: PackedVector2Array) -> void:
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	var surface: PackedVector3Array = grid.get_render_geometry().water_vertices
	assert(scene.use_shoreline_seed)
	_check_controls(scene, false)
	var floor_202: Mesh = scene._seafloor.mesh
	var bed_202 := floor_202.surface_get_arrays(0)
	assert(_wave_phase(scene) == Vector3.ZERO)
	assert(_ground_offset(scene) == Vector2.ZERO)
	var authored := _land_vertices(scene)
	var authored_plants := _vegetation_transforms(scene, true)
	var first_palm: Node = scene._palms.get_child(0)
	var first_batch: MultiMesh = scene._vegetation.get_child(0).multimesh
	_check_beach_vegetation(scene)
	var authored_heights := _crest_heights(scene)
	assert(authored_heights.max() - authored_heights.min() > 0.2)
	assert(scene.layout == scene.Layout.AUTHORED)
	scene.layout = scene.Layout.PROCEDURAL
	assert(_ground_offset(scene) == Vector2.ZERO)
	_check_controls(scene, true)
	var heights := _crest_heights(scene)
	assert(heights.min() >= scene.minimum_cliff_height - 0.00001)
	assert(heights.max() <= scene.maximum_cliff_height + 0.00001)
	assert(heights.max() - heights.min() > 0.15)
	var generated := _land_vertices(scene)
	_check_mooring(scene)
	_check_landing(scene)
	var original_landing: Transform3D = scene._beached.transform
	var original_mooring: Vector3 = scene._boat.position
	var generated_plants := _vegetation_transforms(scene, true)
	assert(scene._palms.get_child(0) == first_palm)
	assert(scene._vegetation.get_child(0).multimesh == first_batch)
	_check_beach_vegetation(scene)
	assert(generated != authored)
	var length := 0.0
	for run in scene._profile.segments(0).runs:
		length += run.length
	assert(is_equal_approx(length * grid.get_diameter(), scene._profile.curves()[0].get_baked_length()))
	_check_geometry(scene, grid, coast, grid.get_divisions())
	assert(scene._seafloor.mesh == floor_202)
	scene.shoreline_seed = 203
	assert(generated != _land_vertices(scene))
	assert(generated_plants != _vegetation_transforms(scene))
	_check_mooring(scene)
	assert(scene._boat.position != original_mooring)
	_check_landing(scene)
	assert(scene._beached.transform != original_landing)
	var floor_203: Mesh = scene._seafloor.mesh
	var bed_203 := floor_203.surface_get_arrays(0)
	assert(bed_203[Mesh.ARRAY_VERTEX] != bed_202[Mesh.ARRAY_VERTEX])
	assert(bed_203[Mesh.ARRAY_COLOR] != bed_202[Mesh.ARRAY_COLOR])
	var phase_203 := _wave_phase(scene)
	assert(phase_203 != Vector3.ZERO)
	var offset_203 := _ground_offset(scene)
	assert(offset_203 != Vector2.ZERO)
	_check_seafloor(scene)
	scene.shoreline_seed = 202
	assert(generated == _land_vertices(scene))
	assert(generated_plants == _vegetation_transforms(scene))
	assert(scene._boat.position == original_mooring)
	assert(scene._beached.transform == original_landing)
	assert(scene._seafloor.mesh.surface_get_arrays(0) == bed_202)
	assert(_wave_phase(scene) == Vector3.ZERO)
	assert(_ground_offset(scene) == Vector2.ZERO)

	# Crossing the other limit moves it to the new value.
	scene.minimum_cliff_height = 0.95
	assert(scene.maximum_cliff_height == 0.95)
	for y in _crest_heights(scene):
		assert(is_equal_approx(y, 0.95))
	scene.maximum_cliff_height = 0.6
	assert(scene.minimum_cliff_height == 0.6)
	for y in _crest_heights(scene):
		assert(is_equal_approx(y, 0.6))
	scene.maximum_playa_length = 3
	scene.maximum_cliff_length = 1
	scene.minimum_playa_width = 0.45
	scene.maximum_playa_width = 0.45
	scene.transition_length = 1.5
	assert(not scene._profile.segments(0).fallback)
	for run in scene._profile.segments(0).runs:
		var bounds := Vector2(1, 1) if run.rock else Vector2(2, 3)
		assert(run.length >= bounds.x - 0.00001 and run.length <= bounds.y + 0.00001)
		assert(is_equal_approx(run.width, 0.45) and is_equal_approx(run.height, 0.6))
	_check_geometry(scene, grid, coast, grid.get_divisions())
	assert(grid.get_render_geometry().water_vertices == surface)
	assert(grid.get_water_feature_preview() == water)
	assert(grid.get_drainage_preview() == drainage)

	generated = _land_vertices(scene)
	generated_plants = _vegetation_transforms(scene)
	scene.use_shoreline_seed = false
	_check_controls(scene, true)
	scene.water_seed = 203
	assert(_land_vertices(scene) == generated)
	assert(generated_plants == _vegetation_transforms(scene))
	assert(scene._seafloor.mesh.surface_get_arrays(0) == bed_203)
	assert(_wave_phase(scene) == phase_203)
	assert(_ground_offset(scene) == Vector2.ZERO)
	var independent_floor: Mesh = scene._seafloor.mesh
	var independent_ocean: Mesh = scene.terrain.get_node("WaterSurface").mesh
	scene.water_seed = 203
	assert(scene.terrain.get_node("WaterSurface").mesh == independent_ocean)
	assert(scene._seafloor.mesh == independent_floor)
	scene.shoreline_seed = 203
	assert(_land_vertices(scene) != generated)
	assert(scene._seafloor.mesh == independent_floor)
	assert(_wave_phase(scene) == phase_203)
	assert(_ground_offset(scene) == offset_203)
	scene.water_seed = 202
	assert(scene._seafloor.mesh.surface_get_arrays(0) == bed_202)
	assert(_wave_phase(scene) == Vector3.ZERO)
	assert(_ground_offset(scene) == offset_203)
	scene.use_shoreline_seed = true
	_check_controls(scene, true)
	assert(scene._seafloor.mesh.surface_get_arrays(0) == bed_203)
	assert(_wave_phase(scene) == phase_203)
	scene.layout = scene.Layout.AUTHORED
	assert(_land_vertices(scene) == authored)
	assert(authored_plants == _vegetation_transforms(scene))
	assert(scene._seafloor.mesh.surface_get_arrays(0) == bed_202)
	assert(_wave_phase(scene) == Vector3.ZERO)
	assert(_ground_offset(scene) == Vector2.ZERO)
	scene.shoreline_seed = 202
	print("C9.1 passed: linked and independent seabed and wave seeds")
	print("B10.1 passed: seeded runs, Inspector settings, water levels and authored restoration")


func _ground_offset(scene) -> Vector2:
	var ground: ShaderMaterial = scene.banks.material_override
	for tile: MeshInstance3D in scene._land:
		assert(tile.get_active_material(0) == ground)
	var noise: NoiseTexture2D = ground.get_shader_parameter("ground_noise")
	assert(noise.seamless)
	var offset: Vector2 = ground.get_shader_parameter("ground_offset")
	assert(offset.is_finite())
	return offset


func _check_landing(scene) -> void:
	var boat: MeshInstance3D = scene._beached
	assert(boat.visible and boat.mesh != scene._boat.mesh)
	assert(not boat.material_override.get_shader_parameter("effects"))
	assert(boat.global_basis.get_scale().is_equal_approx(Vector3.ONE))
	assert(boat.position.distance_to(scene._boat.position) >= 1.0)
	var landing: Vector4 = scene._ocean_material.get_shader_parameter("landing")
	assert(scene._ocean_material.get_shader_parameter("has_landing"))
	var center := Vector2(boat.position.x, boat.position.z)
	var bow := Vector2(boat.basis.x.x, boat.basis.x.z).normalized()
	assert(center.is_equal_approx(Vector2(landing.x, landing.y)))
	assert(bow.is_equal_approx(Vector2(landing.z, landing.w)))
	assert(scene._profile.closest(center).distance_to(center) < 0.001)
	assert(scene._profile.shore(center).y < 0.06)
	assert(_covered(center + bow * 0.20, _land_vertices(scene)))
	assert(_covered(center - bow * 0.24, scene.terrain.get_node("WaterSurface").mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]))
	assert(boat.global_basis.x.y > 0.0)
	var floorboard := boat.transform * Vector3(-0.25, 0.014, 0.0)
	assert(floorboard.y > scene._water[0].y)


func _check_mooring(scene) -> void:
	var boat: MeshInstance3D = scene._boat
	var hull: ShaderMaterial = boat.material_override
	var ocean: ShaderMaterial = scene._ocean_material
	var center := Vector2(boat.position.x, boat.position.z)
	var bow := Vector2(boat.basis.x.x, boat.basis.x.z)
	assert(boat.position.y == scene._water[0].y and boat.global_basis.get_scale().is_equal_approx(Vector3.ONE))
	assert(boat.mesh.get_aabb().size.x > 0.45)
	for material in [hull, ocean]:
		assert(center.is_equal_approx(material.get_shader_parameter("mooring")))
		assert(bow.is_equal_approx(material.get_shader_parameter("bow")))
	# The boat shader samples open swells beyond the 0.76 breaker fade.
	var shore: Vector2 = scene._profile.closest(center)
	assert(center.distance_to(shore) >= 0.76)
	if scene.layout == scene.Layout.AUTHORED:
		assert(absf(shore.x - 8.67) < 0.6)
	else:
		assert(scene._profile.shore(shore).y < 0.5)
	var vertices: PackedVector3Array = scene.terrain.get_node("WaterSurface").mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	for x in [-0.26, 0.0, 0.26]:
		assert(_covered(center + bow * x, vertices))


func _wave_phase(scene) -> Vector3:
	var ocean: MeshInstance3D = scene.terrain.get_node("WaterSurface")
	var phase: Vector3 = ocean.material_override.get_shader_parameter("wave_phase")
	assert(phase.is_finite())
	for material: ShaderMaterial in [scene.banks.material_override, scene._spray.material_override, scene._boat.material_override]:
		assert(material.get_shader_parameter("wave_phase") == phase)
	return phase


func _land_vertices(scene) -> PackedVector3Array:
	var vertices := PackedVector3Array()
	for tile: MeshInstance3D in scene._land:
		vertices.append_array(tile.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX])
	return vertices


func _check_controls(scene, procedural: bool) -> void:
	var properties := {}
	for property in scene.get_property_list():
		properties[property.name] = property
	assert(bool(properties.water_seed.usage & PROPERTY_USAGE_EDITOR) == (not scene.use_shoreline_seed))
	for prefix in ["minimum_", "maximum_"]:
		for field in ["playa_length", "cliff_length", "playa_width", "cliff_height"]:
			var control: Dictionary = properties[prefix + field]
			assert(control.type == (TYPE_INT if field.ends_with("_length") else TYPE_FLOAT))
			assert(bool(control.usage & PROPERTY_USAGE_EDITOR) == procedural)


func _crest_heights(scene) -> Array[float]:
	var heights: Array[float] = []
	for tile: MeshInstance3D in scene._land:
		var surface := tile.mesh.surface_get_arrays(0)
		var rock: PackedVector2Array = surface[Mesh.ARRAY_TEX_UV2]
		for i in rock.size():
			# Only measure full rock above the face, before the inland blend.
			var d: float = surface[Mesh.ARRAY_TEX_UV][i].x
			var roughness := rock[i].y
			if rock[i].x > 0.99999 and d >= 0.14 + 0.055 * roughness and d <= 0.28 + 0.08 * roughness:
				heights.append(surface[Mesh.ARRAY_VERTEX][i].y)
	assert(not heights.is_empty())
	return heights


func _tile_center(tile: Array) -> Vector2:
	var center := Vector2.ZERO
	for corner: Vector3 in tile[1]:
		center += Vector2(corner.x, corner.z)
	return center / tile[1].size()


func _covered(point: Vector2, triangles: PackedVector3Array) -> bool:
	for i in range(0, triangles.size(), 3):
		var a := triangles[i]
		var b := triangles[i + 1]
		var c := triangles[i + 2]
		if Geometry2D.is_point_in_polygon(point, PackedVector2Array([
				Vector2(a.x, a.z), Vector2(b.x, b.z), Vector2(c.x, c.z)])):
			return true
	return false


func _check_sea_fixture(main) -> void:
	var scene := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	# Extend the sea inland by two tiles and surround one offshore tile with water.
	scene.rows[5] = "PPPPPWPPPPPP"
	scene.rows[6] = "PPPPPPWPPPPPP"
	scene.rows[10] = "WWWWPWWWW"
	root.add_child(scene)
	var grid: HexagonalRidgeHexGrid = scene.terrain
	var water := grid.get_water_feature_preview()
	var drainage := grid.get_drainage_preview()
	var geometry := grid.get_render_geometry()
	var ocean: MeshInstance3D = grid.get_node("WaterSurface")
	var material: ShaderMaterial = ocean.material_override
	var banks: ShaderMaterial = scene.banks.material_override
	assert(material != main.terrain.get_node("WaterSurface").material_override)
	var original_mesh := ocean.mesh
	var original_floor: Mesh = scene._seafloor.mesh
	var original_banks: Mesh = scene.banks.mesh
	scene.water_effects = false
	scene.seabed = false
	assert(not scene.is_processing() and not material.get_shader_parameter("effects"))
	assert(not scene._spray.visible)
	assert(not scene._boat.material_override.get_shader_parameter("effects"))
	assert(not material.get_shader_parameter("seabed"))
	assert(not scene._seafloor.visible and scene._seafloor.mesh == original_floor)
	assert(ocean.mesh == original_mesh)
	scene.water_effects = true
	scene.seabed = true
	assert(scene.is_processing() and material.get_shader_parameter("effects"))
	assert(material.get_shader_parameter("seabed"))
	assert(scene._seafloor.visible and scene._seafloor.mesh == original_floor)
	assert(ocean.mesh == original_mesh)
	scene._process(0.5)
	assert(is_equal_approx(material.get_shader_parameter("wave_time"), 0.5))
	assert(is_equal_approx(banks.get_shader_parameter("wave_time"), 0.5))
	scene.wave_height = 0.04
	scene.wavelength = 1.5
	scene.wave_speed = 0.0
	assert(not scene.is_processing())
	scene.wave_speed = 0.75
	assert(scene.is_processing())
	scene.wave_direction = 30.0
	scene.foam_intensity = 0.5
	scene._process(0.25)
	assert(scene._spray.visible)
	for surface in [material, banks, scene._spray.material_override, scene._boat.material_override]:
		assert(is_equal_approx(surface.get_shader_parameter("foam_intensity"), 0.5))
		assert(is_equal_approx(surface.get_shader_parameter("wave_time"), 0.75))
	scene.foam_intensity = 0.0
	assert(not scene._spray.visible)
	scene.foam_intensity = 0.5
	scene.wave_height = 0.0
	assert(not scene._spray.visible)
	scene.wave_height = 0.04
	assert(is_equal_approx(material.get_shader_parameter("wave_height"), 0.04))
	assert(is_equal_approx(material.get_shader_parameter("wavelength"), 1.5))
	assert(is_equal_approx(material.get_shader_parameter("wave_speed"), 0.75))
	for surface in [material, banks, scene._spray.material_override, scene._boat.material_override]:
		var direction: Vector2 = surface.get_shader_parameter("wave_direction")
		assert(direction.is_equal_approx(Vector2(0.5, -sqrt(3.0) / 2.0)))
	assert(ocean.mesh == original_mesh and scene.banks.mesh == original_banks)
	assert(water.bodies.size() == 1 and water.bodies[0].ocean)
	assert(water.bodies[0].tiles.size() == 42)
	assert(scene._profile.curves().size() == 2 and scene.outlines[1][0] == scene.outlines[1][-1])
	_check_seabed(ocean.mesh, false)
	assert(scene.outlines[1].size() == 7)
	var tiles := grid.get_biome_preview_tiles()
	var inlet := [50, 63, 75, 87, 97] # Inlet tip to open sea.
	scene.displacement = 0.035
	_check_mooring(scene)
	for mode in [scene.Layout.AUTHORED, scene.Layout.PROCEDURAL]:
		scene.layout = mode
		_check_seafloor(scene)
		for path in scene.outlines:
			_check_geometry(scene, grid, path, grid.get_divisions())
		var sea: PackedVector3Array = grid.get_node("WaterSurface").mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		var land := _land_vertices(scene)
		for index in [91, 107]: # Peninsula and island.
			var center := _tile_center(tiles[index])
			assert(_covered(center, land) and not _covered(center, sea))
		for i in inlet.size() - 1:
			var start := _tile_center(tiles[inlet[i]])
			var end := _tile_center(tiles[inlet[i + 1]])
			for step in 7:
				var point := start.lerp(end, step / 6.0)
				assert(_covered(point, sea))
				for curve: Curve2D in scene._profile.curves():
					assert(point.distance_to(curve.get_closest_point(point)) > 0.24)
		var strip: PackedVector3Array = scene.banks.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		assert(strip.size() == water.shorelines.size() / 2 * grid.get_divisions() * 6)
		assert(grid.get_water_feature_preview() == water)
		assert(grid.get_drainage_preview() == drainage)
		assert(grid.get_render_geometry().water_vertices == geometry.water_vertices)
	print("B11 sea fixture passed: ", water.shorelines.size() / 2, " edges")
	scene.queue_free()
