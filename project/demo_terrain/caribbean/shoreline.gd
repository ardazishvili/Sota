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


# Map existing edge subdivisions to circular fillets. Both halves share the
# bisector sample. Each 120-degree hex corner turns through 60 degrees.
static func arcs(paths: Array[PackedVector2Array], divisions: int, trim: float) -> Dictionary:
	var targets := {}
	var steps := maxi(1, roundi(divisions * trim))
	for path in paths:
		var closed := path[0] == path[-1]
		for i in range(0 if closed else 1, path.size() - 1):
			var corner := path[i]
			var a := path[i - 1 if i else -2] - corner
			var b := path[i + 1] - corner
			var center := corner + (a + b) * (2.0 * trim)
			var radius := corner + a * trim - center
			var angle := radius.angle_to(corner + b * trim - center)
			for j in range(-steps, steps + 1):
				var source := corner + (a if j < 0 else b) * (float(absi(j)) / divisions)
				var id := key(Vector3(source.x, 0, source.y))
				targets[id] = center + radius.rotated(angle * (0.5 + 0.5 * j / steps))
	return targets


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


# Sample every alternative against the same B1 subdivisions.
static func sample_targets(paths: Array[PackedVector2Array], divisions: int, sampler: Callable) -> Dictionary:
	var targets := {}
	for path in paths:
		var curve: PackedVector2Array = sampler.call(path, divisions)
		for edge in path.size() - 1:
			for j in divisions:
				var p := path[edge].lerp(path[edge + 1], float(j) / divisions)
				targets[key(Vector3(p.x, 0, p.y))] = curve[edge * divisions + j]
	return targets


static func chaikin(path: PackedVector2Array, divisions: int, passes: int) -> PackedVector2Array:
	# Carry the original edge parameter in z through each corner cut.
	var closed := path[0] == path[-1]
	var edges := path.size() - 1
	var points := PackedVector3Array()
	for i in range(-1 if closed else 0, edges + (2 if closed else 1)):
		var p := path[posmod(i, edges) if closed else i]
		points.append(Vector3(p.x, p.y, i))
	for step in passes:
		var cut := PackedVector3Array([points[0]])
		for i in points.size() - 1:
			cut.append(points[i].lerp(points[i + 1], 0.25))
			cut.append(points[i].lerp(points[i + 1], 0.75))
		cut.append(points[-1])
		points = cut

	# Include the actual cut points on the six-division Caribbean mesh.
	var knots := [0.0, 0.125, 0.25, 0.5, 0.75, 0.875]
	if passes == 2:
		knots = [0.0, 0.125, 0.375, 0.5, 0.625, 0.875]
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


static func catmull_rom(path: PackedVector2Array, divisions: int) -> PackedVector2Array:
	var edges := path.size() - 1
	if edges < 1:
		return path.duplicate()

	var closed := path[0] == path[-1]
	var samples := PackedVector2Array()
	for i in edges:
		var a := path[i]
		var b := path[i + 1]
		var before := path[i - 1] if i > 0 else (path[-2] if closed else a * 2.0 - b)
		var after := path[i + 2] if i + 1 < edges else (path[1] if closed else b * 2.0 - a)

		# Centripetal knot intervals are the square roots of chord lengths.
		var left := sqrt(before.distance_to(a))
		var span := sqrt(a.distance_to(b))
		var right := sqrt(b.distance_to(after))
		var start_tangent := Vector2.ZERO
		var end_tangent := Vector2.ZERO
		if left > 0.0 and span > 0.0:
			start_tangent = (a - before) * (span / left) + (b - a)
			start_tangent -= (b - before) * (span / (left + span))
		if right > 0.0 and span > 0.0:
			end_tangent = (b - a) + (after - b) * (span / right)
			end_tangent -= (after - a) * (span / (span + right))

		samples.append(a)
		for j in range(1, divisions):
			var t := float(j) / divisions
			var u := 1.0 - t
			var point := a.lerp(b, t * t * (3.0 - 2.0 * t))
			point += t * u * (u * start_tangent - t * end_tangent)
			samples.append(point)
	samples.append(path[-1])
	return samples


# Convolve the signed distance with a circular kernel. Its support, including
# the contour displacement, fits inside the three neighboring hex edges.
static func smooth_field(path: PackedVector2Array, divisions: int) -> PackedVector2Array:
	var edges := path.size() - 1
	var closed := path[0] == path[-1]
	var normals := PackedVector2Array()
	for i in edges:
		normals.append((path[i + 1] - path[i]).orthogonal().normalized())

	var kernel := PackedVector2Array()
	for k in 12:
		kernel.append(Vector2.from_angle(k * TAU / 12.0) * 0.16)

	var result := PackedVector2Array()
	for i in edges:
		var previous := posmod(i - 1, edges)
		var following := (i + 1) % edges
		var first := -1 if closed or i > 0 else 0
		var last := 1 if closed or i + 1 < edges else 0
		var start_normal := (normals[previous] + normals[i]).normalized() if first < 0 else normals[i]
		var end_normal := (normals[i] + normals[following]).normalized() if last > 0 else normals[i]
		for j in divisions:
			var source := path[i].lerp(path[i + 1], float(j) / divisions)
			if not closed and i == 0 and j == 0:
				result.append(source)
				continue

			var direction := start_normal if j == 0 else normals[i]
			var shift := 0.0
			# Project onto the zero contour using the mean directional derivative.
			for iteration in 3:
				var value := 0.0
				var slope := 0.0
				for offset in kernel:
					var point := source + direction * shift + offset
					var nearest := Vector2.ZERO
					var distance_squared := INF
					var normal := Vector2.ZERO
					for neighbor in range(first, last + 1):
						var edge := posmod(i + neighbor, edges)
						var a := path[edge]
						var b := path[edge + 1]
						var closest := Geometry2D.get_closest_point_to_segment(point, a, b)
						var delta := point - closest
						var candidate := delta.length_squared()
						if candidate < distance_squared:
							distance_squared = candidate
							nearest = delta
							normal = normals[edge]
							# At a shared vertex the bisector determines the sign.
							if closest == path[i]:
								normal = start_normal
							elif closest == path[i + 1]:
								normal = end_normal
					var distance := sqrt(distance_squared)
					var side := -1.0 if nearest.dot(normal) < 0.0 else 1.0
					value += side * distance
					slope += side * nearest.dot(direction) / distance if distance > 0.0 else normal.dot(direction)
				if absf(value) < 0.00001 or slope <= 0.0:
					break
				shift = clampf(shift - value / slope, -0.06, 0.06)
			result.append(source + direction * shift)
	result.append(result[0] if closed else path[-1])
	return result
