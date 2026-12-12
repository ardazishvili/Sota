@tool
extends RefCounted

const WATER_BIOME := 3
const FALLBACK_COVER := 5 # Grassland
const SAMPLES_PER_TILE := 48.0
const MAX_TEXTURE_SIZE := 1536
# The signed distance is stored in tile diameters across this interval.
const DISTANCE_LIMIT := 0.30

var texture: ImageTexture
var bounds := Vector4.ZERO


func _init(tiles: Array, shorelines: PackedInt32Array, overlay: Array, diameter: float) -> void:
	if shorelines.is_empty() or diameter <= 0.0:
		return

	var centers := PackedVector2Array()
	var minimum := Vector2(INF, INF)
	var maximum := -minimum
	for tile in tiles:
		var center := Vector2.ZERO
		for point: Vector3 in tile[1]:
			center += Vector2(point.x, point.z)
		center /= tile[1].size()
		centers.append(center)
		minimum = minimum.min(center)
		maximum = maximum.max(center)

	var origin := minimum - Vector2.ONE * diameter
	var span := maximum - minimum + Vector2.ONE * diameter * 2.0
	var spacing := maxf(diameter / SAMPLES_PER_TILE, maxf(span.x, span.y) / MAX_TEXTURE_SIZE)
	var size := Vector2i((span / spacing).ceil())
	var pixels := PackedByteArray()
	pixels.resize(size.x * size.y * 2)

	# Paint the original water classification before measuring distance to its boundary.
	var radius := diameter * 0.5
	var apothem := diameter * sqrt(3.0) * 0.25
	for i in tiles.size():
		if tiles[i][0] != WATER_BIOME:
			continue
		var center := (centers[i] - origin) / spacing - Vector2.ONE * 0.5
		var start := Vector2i((center - Vector2.ONE * radius / spacing).ceil())
		var finish := Vector2i((center + Vector2.ONE * radius / spacing).floor())
		for y in range(start.y, finish.y + 1):
			for x in range(start.x, finish.x + 1):
				var offset := (Vector2(x, y) - center).abs() * spacing
				if offset.x <= apothem and offset.x * 0.5 + offset.y * (2.0 * apothem / diameter) <= apothem:
					pixels[2 * (y * size.x + x)] = 255

	var reach := DISTANCE_LIMIT * diameter / spacing
	for i in range(0, shorelines.size(), 2):
		var land := shorelines[i]
		var water := shorelines[i + 1]
		var corners: PackedVector3Array = tiles[land][1]
		var edge := _shore_edge(corners, centers[water])
		var a := (edge[0] - origin) / spacing - Vector2.ONE * 0.5
		var b := (edge[1] - origin) / spacing - Vector2.ONE * 0.5
		var direction := b - a
		var length_squared := direction.length_squared()
		var start := Vector2i((a.min(b) - Vector2.ONE * reach).ceil()).max(Vector2i.ZERO)
		var finish := Vector2i((a.max(b) + Vector2.ONE * reach).floor()).min(size - Vector2i.ONE)
		var cover: int = overlay[land].land_cover if overlay.size() == tiles.size() else FALLBACK_COVER
		if cover == 0:
			cover = FALLBACK_COVER
		for y in range(start.y, finish.y + 1):
			for x in range(start.x, finish.x + 1):
				var offset := Vector2(x, y) - a
				var projection := clampf(offset.dot(direction) / length_squared, 0.0, 1.0)
				var distance := (offset - direction * projection).length()
				if distance >= reach:
					continue
				var index := 2 * (y * size.x + x)
				var magnitude := roundi(distance / reach * 127.0)
				var previous := pixels[index]
				var water_side := previous >= 128
				if magnitude < (previous - 128 if water_side else 127 - previous):
					pixels[index] = 128 + magnitude if water_side else 127 - magnitude
					pixels[index + 1] = cover

	bounds = Vector4(origin.x, origin.y, size.x * spacing, size.y * spacing)
	texture = ImageTexture.create_from_image(Image.create_from_data(size.x, size.y, false, Image.FORMAT_RG8, pixels))


func _shore_edge(corners: PackedVector3Array, water_center: Vector2) -> PackedVector2Array:
	var edge := PackedVector2Array()
	var closest := INF
	for i in corners.size():
		var first := corners[i]
		var second := corners[(i + 1) % corners.size()]
		var a := Vector2(first.x, first.z)
		var b := Vector2(second.x, second.z)
		var distance := ((a + b) * 0.5).distance_squared_to(water_center)
		if distance < closest:
			closest = distance
			edge = PackedVector2Array([a, b])
	return edge
