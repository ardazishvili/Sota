extends RefCounted

const WATER_BIOME := 3


static func run(parent: Node) -> String:
	var grid := RectRidgeHexGrid.new()
	parent.add_child(grid)
	const SIZE := 17
	grid.set_width(SIZE)
	grid.set_height(SIZE)
	grid.set_divisions(2)
	grid.set_biomes("P".repeat(144) + "W" + "P".repeat(144), SIZE, SIZE)
	grid.set_terrain_log_level(2)
	grid.set_render_rivers(true)
	grid.set_terrain_log_level(0)

	var error := _check_river_crossings(grid, false)
	grid.set_width(1)
	grid.set_height(1)
	var network := grid.get_node_or_null("RiverNetwork") as MeshInstance3D
	var cleared := network != null and network.mesh == null
	grid.free()
	if not error.is_empty():
		return "Ridge grid: " + error
	if not cleared:
		return "Ridge grid retained its river mesh after the routes disappeared"

	var globe := RidgePolyhedron.new()
	parent.add_child(globe)
	var noise := FastNoiseLite.new()
	noise.noise_type = FastNoiseLite.TYPE_PERLIN
	noise.frequency = 0.9713
	globe.set_plain_noise(noise)
	var ridge_noise := FastNoiseLite.new()
	ridge_noise.frequency = 1.0
	globe.set_ridge_noise(ridge_noise)
	globe.set_biomes_noise(noise.duplicate() as FastNoiseLite)
	globe.set_patch_resolution(5)
	globe.set_divisions(3)
	globe.set_compression_factor(0.215)
	globe.set_render_rivers(true)
	error = _check_river_crossings(globe, true)
	if error.is_empty():
		error = _check_water_seams(globe)
	globe.set_render_rivers(false)
	network = globe.get_node_or_null("RiverNetwork") as MeshInstance3D
	cleared = network != null and network.mesh == null
	globe.free()
	if not error.is_empty():
		return "Ridge polyhedron: " + error
	if not cleared:
		return "Ridge polyhedron retained its river mesh when rendering was disabled"
	return ""


static func _check_river_crossings(terrain: Node3D, radial: bool) -> String:
	var network := terrain.get_node_or_null("RiverNetwork") as MeshInstance3D
	if network == null or network.mesh == null:
		return "missing river mesh"
	var vertices: PackedVector3Array = network.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
	var tiles: Array = terrain.call("get_biome_preview_tiles")
	var features: Dictionary = terrain.call("get_water_feature_preview")
	var routes: PackedInt32Array = features.rivers
	var incoming := {}
	var upstream_by_tile := {}
	var mouth_count := 0
	for index in range(0, routes.size(), 2):
		var source := routes[index]
		var destination := routes[index + 1]
		incoming[destination] = incoming.get(destination, 0) + 1
		upstream_by_tile[destination] = source
		mouth_count += int(tiles[destination][0] == WATER_BIOME)
		var edge := _shared_edge(tiles[source][1], tiles[destination][1])
		if edge.size() != 2:
			return "route %d -> %d has no shared edge" % [source, destination]
		var midpoint := (edge[0] + edge[1]) * 0.5
		for tile_index in [source, destination]:
			# Flat-grid ribbons terminate at the shared edge of the separate water surface.
			if not radial and tiles[tile_index][0] == WATER_BIOME:
				var water := terrain.get_node_or_null("WaterSurface") as MeshInstance3D
				if water == null or water.mesh == null:
					return "missing flat water surface at river mouth"
				continue
			var point := midpoint.lerp(_center(tiles[tile_index][1]), 0.05)
			if not _ribbon_covers(vertices, point, radial):
				return "gap at route %d -> %d" % [source, destination]
		if not radial:
			# Measure the shared crossing itself, where the ribbon sets its bank width.
			var across := (edge[1] - edge[0]).normalized()
			var diameter: float = terrain.call("get_diameter")
			for side in [-1.0, 1.0]:
				if not _ribbon_covers(vertices, midpoint + across * diameter * 0.03 * side, false):
					return "river is too narrow at route %d -> %d" % [source, destination]
				if _ribbon_covers(vertices, midpoint + across * diameter * 0.11 * side, false):
					return "river is too wide at route %d -> %d" % [source, destination]
	if mouth_count == 0:
		return "fixture generated no river mouths"

	if not radial:
		var confluences := 0
		for id: int in incoming:
			if incoming[id] > 1 and tiles[id][0] != WATER_BIOME:
				confluences += 1
				if not _ribbon_covers(vertices, _center(tiles[id][1]), false):
					return "gap at confluence on tile %d" % id
		if confluences == 0:
			return "grid fixture generated no confluences"
		var diameter: float = terrain.call("get_diameter")
		var bowed_reaches := 0
		for index in range(0, routes.size(), 2):
			var id := routes[index]
			if incoming.get(id, 0) != 1:
				continue
			var center := _center(tiles[id][1])
			var before := center.direction_to(_center(tiles[upstream_by_tile[id]][1]))
			var after := center.direction_to(_center(tiles[routes[index + 1]][1]))
			if before.dot(after) > -0.999:
				continue
			var side := after.cross(Vector3.UP) * diameter * 0.11
			if _ribbon_covers(vertices, center + side, false) or _ribbon_covers(vertices, center - side, false):
				bowed_reaches += 1
		if bowed_reaches == 0:
			return "no opposite-edge reach curved outside its old straight width"
	return ""


static func _check_water_seams(globe: RidgePolyhedron) -> String:
	var tiles := globe.get_biome_preview_tiles()
	var shoreline: PackedInt32Array = globe.get_water_feature_preview().shorelines
	var shore_edges: Array[PackedVector3Array] = []
	for index in range(0, shoreline.size(), 2):
		var edge := _shared_edge(tiles[shoreline[index]][1], tiles[shoreline[index + 1]][1])
		if edge.size() == 2:
			shore_edges.append(PackedVector3Array([edge[0].normalized(), edge[1].normalized()]))

	var inland_count := 0
	var shared_count := 0
	var seam_samples := {}
	var waterline := 1.0 + globe.get_ridge_bottom_offset()
	for id in tiles.size():
		var tile_mesh := globe.get_child(id).get_child(0).get_child(0) as MeshInstance3D
		var vertices: PackedVector3Array = tile_mesh.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		var corners: PackedVector3Array = tiles[id][1]
		var diameter := 2.0 * corners[0].distance_to(_center(corners))
		for point in vertices:
			if not point.is_finite():
				return "terrain has a non-finite vertex"
			var direction := point.normalized()
			if tiles[id][0] == WATER_BIOME:
				var distance := INF
				for edge in shore_edges:
					distance = minf(distance, _shore_distance(direction, edge[0], edge[1]))
				if distance > diameter * 0.07:
					inland_count += 1
					if point.length() > waterline + 0.00001:
						return "inland water rises above the waterline"
			for index in corners.size():
				var normal := corners[index].cross(corners[(index + 1) % corners.size()]).normalized()
				if absf(normal.dot(direction)) > 0.000002:
					continue
				var key := Vector3i((direction * 50000.0).round())
				if seam_samples.has(key) and seam_samples[key][0] != id:
					shared_count += 1
					if absf(seam_samples[key][1] - point.length()) > 0.00002:
						return "adjacent ridge tiles have mismatched seam heights"
				else:
					seam_samples[key] = [id, point.length()]
				break
	if inland_count == 0 or shared_count == 0:
		return "fixture did not exercise inland water and shared edges"
	return ""


static func _shared_edge(first: PackedVector3Array, second: PackedVector3Array) -> PackedVector3Array:
	var edge := PackedVector3Array()
	for a in first:
		for b in second:
			if a.is_equal_approx(b):
				edge.append(a)
				break
	return edge


static func _center(points: PackedVector3Array) -> Vector3:
	var center := Vector3.ZERO
	for point in points:
		center += point
	return center / points.size()


static func _ribbon_covers(vertices: PackedVector3Array, point: Vector3, radial: bool) -> bool:
	var start := Vector3.ZERO if radial else point + Vector3.UP * 4.0
	var direction := point.normalized() if radial else Vector3.DOWN
	# Small globe triangles need a larger scale for the ray helper's absolute tolerance.
	var scale := 100.0 if radial else 1.0
	# Confluence centers can fall exactly on a triangle edge. Probe either side.
	for offset: Vector3 in [Vector3.ZERO, Vector3(0.00001, 0, 0.00001), Vector3(-0.00001, 0, -0.00001)]:
		for index in range(0, vertices.size(), 3):
			if Geometry3D.ray_intersects_triangle(
				start * scale, direction + offset, vertices[index] * scale,
				vertices[index + 1] * scale, vertices[index + 2] * scale
			) != null:
				return true
	return false


static func _shore_distance(point: Vector3, a: Vector3, b: Vector3) -> float:
	var normal := a.cross(b).normalized()
	var projected := point.slide(normal).normalized()
	if a.cross(projected).dot(normal) >= 0.0 and projected.cross(b).dot(normal) >= 0.0:
		return point.distance_to(projected)
	return minf(point.distance_to(a), point.distance_to(b))
