@tool
extends RefCounted

const PALETTE = preload("res://addons/sota/climate_palette.gd")
const WATER_BIOME := 3
const HEX_EDGES := 6
const TEXTURE_SIZE := 1024
const SNOW_SAMPLES_PER_TILE := 16

var _textures: Texture2DArray
var _settings := PackedVector4Array()
var _colors := PackedVector4Array()
var _covers := PackedInt32Array()
var _centers := PackedVector2Array()
var _neighbors: Array[PackedVector4Array] = []
var _inner_radius: float
var _outer_radius: float
var _snow_texture: ImageTexture
var _cold_desert_proximity_texture: ImageTexture
var _snow_bounds: Vector4


func _init(profiles: Dictionary, tiles: Array, overlay: Array, width: float, diameter: float) -> void:
	var apothem := diameter * sqrt(3.0) * 0.25
	_inner_radius = maxf(apothem - width * diameter, 0.0)
	# Include the three centers around each vertex, even with a narrow transition.
	_outer_radius = maxf(apothem + width * diameter, diameter * 0.51)
	_build_textures(profiles)
	_build_neighbors(tiles, overlay, diameter)
	if _textures != null and not tiles.is_empty():
		_build_snow_field(tiles, overlay, diameter)


func apply(material: ShaderMaterial, tile: int) -> void:
	material.set_shader_parameter("land_blend_outer_radius", _outer_radius if _textures != null else 0.0)
	if _textures == null:
		return
	material.set_shader_parameter("land_blend_inner_radius", _inner_radius)
	material.set_shader_parameter("land_blend_textures", _textures)
	material.set_shader_parameter("land_blend_settings", _settings)
	material.set_shader_parameter("land_blend_colors", _colors)
	material.set_shader_parameter("land_blend_cover", _covers[tile])
	material.set_shader_parameter("land_blend_center", _centers[tile])
	material.set_shader_parameter("land_blend_neighbors", _neighbors[tile])
	material.set_shader_parameter("land_snow_texture", _snow_texture)
	material.set_shader_parameter("land_cold_desert_proximity", _cold_desert_proximity_texture)
	material.set_shader_parameter("land_snow_bounds", _snow_bounds)


func _build_textures(profiles: Dictionary) -> void:
	var images: Array[Image] = []
	var layers := {}
	for cover in PALETTE.COLORS.size():
		var profile = profiles.get(cover)
		var texture: Texture2D = profile.ground_texture if profile != null else null
		var layer: int = layers.get(texture, -1)
		if texture != null and layer < 0:
			var pixels := texture.get_image()
			if pixels != null and not pixels.is_empty() and (not pixels.is_compressed() or pixels.decompress() == OK):
				pixels.convert(Image.FORMAT_RGBA8)
				pixels.resize(TEXTURE_SIZE, TEXTURE_SIZE, Image.INTERPOLATE_LANCZOS)
				pixels.generate_mipmaps()
				layer = images.size()
				images.append(pixels)
				layers[texture] = layer

		var fallback_cover := ClimateSettings.LAND_COVER_DESERT if cover == ClimateSettings.LAND_COVER_NONE else cover
		var color: Color = PALETTE.COLORS[fallback_cover] if layer < 0 else profile.tint
		color = color.srgb_to_linear()
		_colors.append(Vector4(color.r, color.g, color.b, profile.palette_blend if layer >= 0 else 0.0))
		var scale: Vector2 = profile.texture_scale if layer >= 0 else Vector2.ONE
		_settings.append(Vector4(scale.x, scale.y, profile.texture_mipmap_bias if layer >= 0 else 0.0, layer))

	if not images.is_empty():
		var texture_array := Texture2DArray.new()
		if texture_array.create_from_images(images) == OK:
			_textures = texture_array


func _build_neighbors(tiles: Array, overlay: Array, diameter: float) -> void:
	var unpaired := {}
	_covers.resize(tiles.size())
	_centers.resize(tiles.size())
	_neighbors.resize(tiles.size())
	for i in tiles.size():
		_covers[i] = overlay[i].land_cover
		var corners: PackedVector3Array = tiles[i][1]
		var center := Vector3.ZERO
		for corner in corners:
			center += corner
		center /= corners.size()
		_centers[i] = Vector2(center.x, center.z)

	for i in tiles.size():
		var neighbors := PackedVector4Array()
		neighbors.resize(HEX_EDGES)
		neighbors.fill(Vector4(0.0, 0.0, 0.0, -1.0))
		if tiles[i][0] != WATER_BIOME:
			var corners: PackedVector3Array = tiles[i][1]
			for edge in corners.size():
				var midpoint := (corners[edge] + corners[(edge + 1) % corners.size()]) * 0.5
				var key := Vector2i((Vector2(midpoint.x, midpoint.z) * (1024.0 / diameter)).round())
				var other := _take_matching_edge(unpaired, key)
				if other.x < 0:
					unpaired[key] = Vector2i(i, edge)
					continue

				var other_neighbors := _neighbors[other.x]
				other_neighbors[other.y] = Vector4(_centers[i].x, _centers[i].y,
						0.0, _covers[i])
				_neighbors[other.x] = other_neighbors
				neighbors[edge] = Vector4(_centers[other.x].x, _centers[other.x].y,
						0.0, _covers[other.x])
		_neighbors[i] = neighbors


func _build_snow_field(tiles: Array, overlay: Array, diameter: float) -> void:
	var spacing := diameter / SNOW_SAMPLES_PER_TILE
	var minimum := _centers[0]
	var maximum := minimum
	for center in _centers:
		minimum = minimum.min(center)
		maximum = maximum.max(center)
	var origin := minimum - Vector2.ONE * diameter
	var span := maximum - minimum + Vector2.ONE * (2.0 * diameter)
	var size := Vector2i((span / spacing).ceil())
	var weights := PackedFloat32Array()
	var snow := PackedFloat32Array()
	var cold_desert_proximity := PackedFloat32Array()
	weights.resize(size.x * size.y)
	snow.resize(weights.size())
	cold_desert_proximity.resize(weights.size())

	# Average snow over a wider neighborhood than the ground-material blend.
	var radius := SNOW_SAMPLES_PER_TILE * 1.5
	for i in _centers.size():
		if tiles[i][0] == WATER_BIOME:
			continue
		var center := (_centers[i] - origin) / spacing - Vector2.ONE * 0.5
		var start := Vector2i((center - Vector2.ONE * radius).ceil()).max(Vector2i.ZERO)
		var end := Vector2i((center + Vector2.ONE * radius).floor()).min(size - Vector2i.ONE)
		var snowy: bool = overlay[i].snow_covered
		for y in range(start.y, end.y + 1):
			for x in range(start.x, end.x + 1):
				var distance_squared := Vector2(x, y).distance_squared_to(center) / (radius * radius)
				var weight := maxf(1.0 - distance_squared, 0.0)
				weight = weight * weight * weight
				var index := y * size.x + x
				weights[index] += weight
				if snowy:
					snow[index] += weight

	# Spread a cold-desert influence field far enough to vary snow across tundra tiles.
	var influence_radius := SNOW_SAMPLES_PER_TILE * 2.5
	for i in _centers.size():
		if tiles[i][0] == WATER_BIOME or _covers[i] != ClimateSettings.LAND_COVER_COLD_DESERT:
			continue
		var center := (_centers[i] - origin) / spacing - Vector2.ONE * 0.5
		var start := Vector2i((center - Vector2.ONE * influence_radius).ceil()).max(Vector2i.ZERO)
		var end := Vector2i((center + Vector2.ONE * influence_radius).floor()).min(size - Vector2i.ONE)
		for y in range(start.y, end.y + 1):
			for x in range(start.x, end.x + 1):
				var distance := Vector2(x, y).distance_to(center) / influence_radius
				if distance >= 1.0:
					continue
				var eased_distance := distance * distance * (3.0 - 2.0 * distance)
				var index := y * size.x + x
				cold_desert_proximity[index] = maxf(cold_desert_proximity[index], 1.0 - eased_distance)

	var data := PackedByteArray()
	data.resize(weights.size())
	var proximity_data := PackedByteArray()
	proximity_data.resize(weights.size())
	for i in data.size():
		if weights[i] > 0.0:
			data[i] = roundi(255.0 * snow[i] / weights[i])
		proximity_data[i] = roundi(255.0 * cold_desert_proximity[i])
	_snow_texture = ImageTexture.create_from_image(Image.create_from_data(size.x, size.y, false, Image.FORMAT_R8, data))
	_cold_desert_proximity_texture = ImageTexture.create_from_image(
			Image.create_from_data(size.x, size.y, false, Image.FORMAT_R8, proximity_data))
	_snow_bounds = Vector4(origin.x, origin.y, size.x * spacing, size.y * spacing)


func _take_matching_edge(unpaired: Dictionary, key: Vector2i) -> Vector2i:
	# Adjacent meshes can place the same midpoint on opposite sides of a rounding boundary.
	for y in range(-1, 2):
		for x in range(-1, 2):
			var nearby := key + Vector2i(x, y)
			if unpaired.has(nearby):
				var edge: Vector2i = unpaired[nearby]
				unpaired.erase(nearby)
				return edge
	return Vector2i(-1, -1)
