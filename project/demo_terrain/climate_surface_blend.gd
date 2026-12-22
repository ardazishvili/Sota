@tool
extends RefCounted

const PALETTE = preload("res://addons/sota/climate_palette.gd")
const WATER_BIOME := 3
const HEX_EDGES := 6
const TEXTURE_SIZE := 1024
const PROXIMITY_SAMPLES_PER_TILE := 16

static var _shared_sources: Array[Texture2D] = []
static var _shared_layers: Dictionary = {}
static var _shared_textures: Texture2DArray

var _textures: Texture2DArray
var _settings := PackedVector4Array()
var _colors := PackedVector4Array()
var _covers := PackedInt32Array()
var _centers := PackedVector2Array()
var _neighbors: Array[PackedVector4Array] = []
var _inner_radius: float
var _outer_radius: float
var _surface_attributes := {}
var _tile_ids := PackedInt32Array()
var _biome_proximity_texture: ImageTexture
var _hot_proximity_texture: ImageTexture
var _proximity_bounds: Vector4


func _init(profiles: Dictionary, tiles: Array, overlay: Array, width: float, diameter: float,
		hot_transition_patches: bool, surface_attributes: Dictionary = {},
		tile_ids: PackedInt32Array = PackedInt32Array()) -> void:
	_surface_attributes = surface_attributes
	_tile_ids = tile_ids
	var apothem := diameter * sqrt(3.0) * 0.25
	_inner_radius = maxf(apothem - width * diameter, 0.0)
	# Include the three centers around each vertex, even with a narrow transition.
	_outer_radius = maxf(apothem + width * diameter, diameter * 0.51)
	_build_textures(profiles)
	if _surface_attributes.is_empty():
		_build_neighbors(tiles, overlay, diameter)
	else:
		_build_typed_neighbors(tiles)
	if _textures != null and not tiles.is_empty():
		_build_proximity_fields(tiles, diameter, hot_transition_patches)


func has_textures() -> bool:
	return _textures != null


func apply(material: ShaderMaterial, tile: int) -> void:
	var attributes: Dictionary = _surface_attributes.get(_tile_ids[tile], {}) if not _surface_attributes.is_empty() else {}
	var outer_radius: float = attributes.get("blend_outer_radius", _outer_radius)
	material.set_shader_parameter("land_blend_outer_radius", outer_radius if _textures != null else 0.0)
	if _textures == null:
		return
	material.set_shader_parameter("land_blend_inner_radius", attributes.get("blend_inner_radius", _inner_radius))
	material.set_shader_parameter("land_blend_textures", _textures)
	material.set_shader_parameter("land_blend_settings", _settings)
	material.set_shader_parameter("land_blend_colors", _colors)
	material.set_shader_parameter("land_blend_cover", _covers[tile])
	material.set_shader_parameter("land_blend_center", _centers[tile])
	material.set_shader_parameter("land_blend_neighbors", _neighbors[tile])
	material.set_shader_parameter("land_biome_proximity", _biome_proximity_texture)
	material.set_shader_parameter("land_hot_proximity", _hot_proximity_texture)
	material.set_shader_parameter("land_proximity_bounds", _proximity_bounds)


func _build_textures(profiles: Dictionary) -> void:
	var sources: Array[Texture2D] = []
	for cover in PALETTE.COLORS.size():
		var profile = profiles.get(cover)
		var texture: Texture2D = profile.ground_texture if profile != null else null
		if texture != null and not sources.has(texture):
			sources.append(texture)
	if sources != _shared_sources or _shared_textures == null:
		var images: Array[Image] = []
		var layers := {}
		for texture in sources:
			var pixels := texture.get_image()
			if pixels != null and not pixels.is_empty() and (not pixels.is_compressed() or pixels.decompress() == OK):
				pixels.convert(Image.FORMAT_RGBA8)
				pixels.resize(TEXTURE_SIZE, TEXTURE_SIZE, Image.INTERPOLATE_LANCZOS)
				pixels.generate_mipmaps()
				layers[texture] = images.size()
				images.append(pixels)
		_shared_sources = sources
		_shared_layers = layers
		_shared_textures = null
		if not images.is_empty():
			var texture_array := Texture2DArray.new()
			if texture_array.create_from_images(images) == OK:
				_shared_textures = texture_array
	_textures = _shared_textures

	for cover in PALETTE.COLORS.size():
		var profile = profiles.get(cover)
		var texture: Texture2D = profile.ground_texture if profile != null else null
		var layer: int = _shared_layers.get(texture, -1)

		var fallback_cover := ClimateSettings.LAND_COVER_DESERT if cover == ClimateSettings.LAND_COVER_NONE else cover
		var color: Color = PALETTE.COLORS[fallback_cover] if layer < 0 else profile.tint
		color = color.srgb_to_linear()
		_colors.append(Vector4(color.r, color.g, color.b, profile.palette_blend if layer >= 0 else 0.0))
		var scale: Vector2 = profile.texture_scale if layer >= 0 else Vector2.ONE
		_settings.append(Vector4(scale.x, scale.y, profile.texture_mipmap_bias if layer >= 0 else 0.0, layer))


func _build_centers(tiles: Array) -> void:
	_centers.resize(tiles.size())
	for i in tiles.size():
		var corners: PackedVector3Array = tiles[i][1]
		var center := Vector3.ZERO
		for corner in corners:
			center += corner
		center /= corners.size()
		_centers[i] = Vector2(center.x, center.z)


func _build_typed_neighbors(tiles: Array) -> void:
	_build_centers(tiles)
	_covers.resize(tiles.size())
	_neighbors.resize(tiles.size())
	var indices := {}
	for i in _tile_ids.size():
		indices[_tile_ids[i]] = i
		_covers[i] = _surface_attributes[_tile_ids[i]].surface_cover
	for i in _tile_ids.size():
		var neighbors := PackedVector4Array()
		neighbors.resize(HEX_EDGES)
		neighbors.fill(Vector4(0.0, 0.0, 0.0, -1.0))
		var slots: PackedInt32Array = _surface_attributes[_tile_ids[i]].blend_neighbours
		for edge in slots.size():
			var neighbor_id := slots[edge]
			if indices.has(neighbor_id):
				var index: int = indices[neighbor_id]
				neighbors[edge] = Vector4(_centers[index].x, _centers[index].y, 0.0, _covers[index])
		_neighbors[i] = neighbors


func _build_neighbors(tiles: Array, overlay: Array, diameter: float) -> void:
	var unpaired := {}
	_build_centers(tiles)
	_covers.resize(tiles.size())
	_neighbors.resize(tiles.size())
	for i in tiles.size():
		_covers[i] = overlay[i].land_cover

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


func _build_proximity_fields(tiles: Array, diameter: float, hot_transition_patches: bool) -> void:
	var spacing := diameter / PROXIMITY_SAMPLES_PER_TILE
	var minimum := _centers[0]
	var maximum := minimum
	for center in _centers:
		minimum = minimum.min(center)
		maximum = maximum.max(center)
	var origin := minimum - Vector2.ONE * diameter
	var span := maximum - minimum + Vector2.ONE * (2.0 * diameter)
	var size := Vector2i((span / spacing).ceil())
	var pixel_count := size.x * size.y
	var proximity := PackedVector4Array()
	var hot_proximity := PackedVector2Array()
	proximity.resize(pixel_count)
	if hot_transition_patches:
		hot_proximity.resize(pixel_count)

	# Keep hot-zone proximity separate so temperate transitions can render on the same grid.
	var influence_radius := PROXIMITY_SAMPLES_PER_TILE * 2.5
	for i in _centers.size():
		if tiles[i][0] == WATER_BIOME:
			continue
		var channel: int
		match _covers[i]:
			ClimateSettings.LAND_COVER_COLD_DESERT:
				channel = 0
			ClimateSettings.LAND_COVER_TUNDRA:
				channel = 1
			ClimateSettings.LAND_COVER_DESERT:
				channel = 2
			ClimateSettings.LAND_COVER_GRASSLAND:
				channel = 3
			ClimateSettings.LAND_COVER_HOT_DESERT, ClimateSettings.LAND_COVER_SAVANNA:
				if not hot_transition_patches:
					continue
				channel = 4 if _covers[i] == ClimateSettings.LAND_COVER_HOT_DESERT else 5
			_:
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
				if channel < 4:
					var influence := proximity[index]
					influence[channel] = maxf(influence[channel], 1.0 - eased_distance)
					proximity[index] = influence
				else:
					var influence := hot_proximity[index]
					influence[channel - 4] = maxf(influence[channel - 4], 1.0 - eased_distance)
					hot_proximity[index] = influence

	var proximity_data := PackedByteArray()
	proximity_data.resize(pixel_count * 4)
	for i in pixel_count:
		for channel in 4:
			proximity_data[4 * i + channel] = roundi(255.0 * proximity[i][channel])
	_biome_proximity_texture = ImageTexture.create_from_image(
			Image.create_from_data(size.x, size.y, false, Image.FORMAT_RGBA8, proximity_data))
	if hot_transition_patches:
		var hot_data := PackedByteArray()
		hot_data.resize(pixel_count * 2)
		for i in hot_proximity.size():
			hot_data[2 * i] = roundi(255.0 * hot_proximity[i].x)
			hot_data[2 * i + 1] = roundi(255.0 * hot_proximity[i].y)
		_hot_proximity_texture = ImageTexture.create_from_image(
				Image.create_from_data(size.x, size.y, false, Image.FORMAT_RG8, hot_data))
	_proximity_bounds = Vector4(origin.x, origin.y, size.x * spacing, size.y * spacing)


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
