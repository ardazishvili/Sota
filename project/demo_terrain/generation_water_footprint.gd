@tool
extends RefCounted

var _cell_size: float
var _buckets := {}


func _init(vertices: PackedVector3Array, cell_size: float) -> void:
	_cell_size = maxf(cell_size, 0.0001)
	for index in range(0, vertices.size(), 3):
		var triangle := PackedVector2Array()
		for corner in 3:
			var point := vertices[index + corner]
			triangle.append(Vector2(point.x, point.z))
		var minimum := _cell(triangle[0].min(triangle[1]).min(triangle[2]))
		var maximum := _cell(triangle[0].max(triangle[1]).max(triangle[2]))
		for x in range(minimum.x, maximum.x + 1):
			for y in range(minimum.y, maximum.y + 1):
				var key := Vector2i(x, y)
				if not _buckets.has(key):
					_buckets[key] = []
				_buckets[key].append(triangle)


func distance_to(point: Vector2, limit: float) -> float:
	var minimum := _cell(point - Vector2.ONE * limit)
	var maximum := _cell(point + Vector2.ONE * limit)
	var distance_squared := limit * limit
	for x in range(minimum.x, maximum.x + 1):
		for y in range(minimum.y, maximum.y + 1):
			for triangle: PackedVector2Array in _buckets.get(Vector2i(x, y), []):
				if Geometry2D.is_point_in_polygon(point, triangle):
					return 0.0
				for corner in 3:
					var nearest := Geometry2D.get_closest_point_to_segment(point, triangle[corner], triangle[(corner + 1) % 3])
					distance_squared = minf(distance_squared, point.distance_squared_to(nearest))
	return sqrt(distance_squared)


# Return the dry portions of a line as pairs of normalized segment parameters.
func dry_intervals(start: Vector2, end: Vector2) -> PackedFloat32Array:
	var direction := end - start
	if direction.is_zero_approx():
		return PackedFloat32Array()
	var minimum := _cell(start.min(end))
	var maximum := _cell(start.max(end))
	var cuts := PackedFloat32Array([0.0, 1.0])
	for x in range(minimum.x, maximum.x + 1):
		for y in range(minimum.y, maximum.y + 1):
			for triangle: PackedVector2Array in _buckets.get(Vector2i(x, y), []):
				for corner in 3:
					var hit: Variant = Geometry2D.segment_intersects_segment(start, end, triangle[corner], triangle[(corner + 1) % 3])
					if hit != null:
						cuts.append(clampf((hit - start).dot(direction) / direction.length_squared(), 0.0, 1.0))
	cuts.sort()
	var dry := PackedFloat32Array()
	for index in range(1, cuts.size()):
		var left := cuts[index - 1]
		var right := cuts[index]
		if right - left < 0.00001:
			continue
		if distance_to(start.lerp(end, (left + right) * 0.5), 0.0001) < 0.0001:
			continue
		if not dry.is_empty() and is_equal_approx(dry[-1], left):
			dry[-1] = right
		else:
			dry.append(left)
			dry.append(right)
	return dry


func _cell(point: Vector2) -> Vector2i:
	return Vector2i((point / _cell_size).floor())
