@tool
extends RefCounted

# Adjacent native tiles compute the same corner with slightly different floats.
static func key(point: Vector3) -> Vector2i:
	return Vector2i((Vector2(point.x, point.z) * 10000.0).round())


# Each hex corner touches at most three tiles, hence at most two shore edges.
# Repeat the starting vertex at the end of a closed path.
static func trace(tiles: Array, pairs: PackedInt32Array) -> Array[PackedVector2Array]:
	var positions := {}
	var neighbors := {}
	for i in range(0, pairs.size(), 2):
		var shared: Array[Vector2i] = []
		for land: Vector3 in tiles[pairs[i]][1]:
			for water: Vector3 in tiles[pairs[i + 1]][1]:
				if key(land) == key(water):
					var id := key(land)
					positions[id] = Vector2(land.x, land.z)
					shared.append(id)
					break
		if shared.size() != 2:
			push_error("Expected two shared shoreline corners at pair %d" % (i / 2))
			return []
		for side in 2:
			neighbors.get_or_add(shared[side], []).append(shared[1 - side])

	var paths: Array[PackedVector2Array] = []
	# Consume open paths first so we never start in the middle of one.
	for degree in [1, 2]:
		for start: Vector2i in neighbors.keys():
			if not neighbors.has(start) or neighbors[start].size() != degree:
				continue
			var path := PackedVector2Array()
			var current := start
			while true:
				path.append(positions[current])
				var links: Array = neighbors[current]
				if links.is_empty():
					neighbors.erase(current)
					break
				var next: Vector2i = links.pop_back()
				neighbors[next].erase(current)
				if links.is_empty():
					neighbors.erase(current)
				current = next
			paths.append(path)
	return paths


static func deform(vertices: PackedVector3Array, targets: Dictionary) -> PackedVector3Array:
	var result := vertices.duplicate()
	for i in vertices.size():
		var id := key(vertices[i])
		if targets.has(id):
			var point: Vector2 = targets[id]
			result[i] = Vector3(point.x, vertices[i].y, point.y)
	return result


# Native water uses one triangle per hex side. Split its outer edge to
# match the land and bank samples before moving their shared vertices.
static func water_fan(vertices: PackedVector3Array, divisions: int) -> PackedVector3Array:
	var result := PackedVector3Array()
	for i in range(0, vertices.size(), 3):
		var a := vertices[i + 1]
		var b := vertices[i + 2]
		for j in divisions:
			result.append(vertices[i])
			result.append(a.lerp(b, float(j) / divisions))
			result.append(a.lerp(b, float(j + 1) / divisions))
	return result


# Split the long radial edges after deformation. Preserve the exact outer
# edge of each wedge so the water still shares every bank segment.
static func water_rings(fan: PackedVector3Array, rings: int) -> PackedVector3Array:
	var result := PackedVector3Array()
	for i in range(0, fan.size(), 3):
		var center := fan[i]
		var left := center
		var right := center
		for ring in range(1, rings + 1):
			var t := float(ring) / rings
			var a := fan[i + 1] if ring == rings else center.lerp(fan[i + 1], t)
			var b := fan[i + 2] if ring == rings else center.lerp(fan[i + 2], t)
			result.append_array([left, a, b])
			if ring > 1:
				result.append_array([left, b, right])
			left = a
			right = b
	return result


# Limit drift by the clearance to nonadjacent sections of this coast.
static func clearance(curve: PackedVector2Array, i: int, divisions: int) -> float:
	var gap := 0.8
	for j in curve.size() - 1:
		var steps := absi(i - j)
		if curve[0] == curve[-1]:
			steps = mini(steps, curve.size() - 1 - steps)
		if steps <= 2 * divisions:
			continue
		var point := Geometry2D.get_closest_point_to_segment(curve[i], curve[j], curve[j + 1])
		gap = minf(gap, curve[i].distance_to(point))
	return smoothstep(0.2, 0.8, gap)


# Use the same ordered points for the bank strip and both sides of the waterline.
static func sample_coast(path: PackedVector2Array, divisions: int, amplitude: float,
		targets: Dictionary) -> PackedVector2Array:
	var noise := FastNoiseLite.new()
	noise.seed = 202
	noise.frequency = 1.45
	noise.fractal_octaves = 2
	var curve := chaikin(path, divisions)
	var result := PackedVector2Array()
	var closed := path[0] == path[-1]
	for edge in path.size() - 1:
		for j in divisions:
			var p := path[edge].lerp(path[edge + 1], float(j) / divisions)
			var i := edge * divisions + j
			var sample := curve[i]
			if amplitude > 0.0 and (i > 0 or closed):
				var tangent := curve[i + 1] - curve[i - 1 if i else -2]
				var shift := amplitude * noise.get_noise_2dv(sample) * clearance(curve, i, divisions)
				sample += tangent.normalized().orthogonal() * shift
			targets[key(Vector3(p.x, 0, p.y))] = sample
			result.append(sample)
	result.append(result[0] if closed else path[-1])
	return result


static func chaikin(path: PackedVector2Array, divisions: int) -> PackedVector2Array:
	# Carry the original edge parameter in z through each corner cut.
	var closed := path[0] == path[-1]
	var edges := path.size() - 1
	var points := PackedVector3Array()
	for i in range(-1 if closed else 0, edges + (2 if closed else 1)):
		var p := path[posmod(i, edges) if closed else i]
		points.append(Vector3(p.x, p.y, i))
	for step in 2:
		var cut := PackedVector3Array([points[0]])
		for i in points.size() - 1:
			cut.append(points[i].lerp(points[i + 1], 0.25))
			cut.append(points[i].lerp(points[i + 1], 0.75))
		cut.append(points[-1])
		points = cut

	# Include the actual cut points on the six-division Caribbean mesh.
	var knots := [0.0, 0.125, 0.375, 0.5, 0.625, 0.875]
	var result := PackedVector2Array()
	var segment := 0
	for i in edges * divisions + 1:
		var t := float(i) / divisions
		if divisions == 6:
			t = floorf(t) + knots[i % divisions]
		while points[segment + 1].z < t:
			segment += 1
		var a := points[segment]
		var b := points[segment + 1]
		var sample := a.lerp(b, inverse_lerp(a.z, b.z, t))
		result.append(Vector2(sample.x, sample.y))
	return result


# Inland distances are positive. The wet lip crosses the water at zero.
static func height(distance: float, width: float, level: float, inland: float) -> float:
	var sand := 0.32 * distance if distance < 0.0 else 0.10 * distance + 0.045 * smoothstep(0.0, 0.18, distance)
	return lerpf(level + sand, inland, smoothstep(width * 0.68, width + 0.36, distance))


# A short continuation beneath the surface. The first ring shares every
# sample with the land and water meshes, including the repeated lake seam.
static func slope(curve: PackedVector2Array, level: float, water_side: Vector2) -> PackedVector3Array:
	var closed := curve[0] == curve[-1]
	var side := signf((curve[1] - curve[0]).orthogonal().dot(water_side - curve[0]))
	var vertices := PackedVector3Array()
	var previous := Vector3.ZERO
	var bottom := Vector3.ZERO
	for i in curve.size():
		var a := curve[i - 1] if i > 0 else (curve[-2] if closed else curve[0])
		var b := curve[i + 1] if i + 1 < curve.size() else (curve[1] if closed else curve[-1])
		var normal := (b - a).normalized().orthogonal() * side
		var point := curve[i]
		var edge := Vector3(point.x, level, point.y)
		var toe := point + normal * 0.075
		var deep := Vector3(toe.x, height(-0.075, 0.0, level, level), toe.y)
		if i > 0:
			vertices.append_array([previous, edge, deep, previous, deep, bottom])
		previous = edge
		bottom = deep
	if side > 0:
		vertices.reverse()
	return vertices
