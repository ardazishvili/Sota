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
