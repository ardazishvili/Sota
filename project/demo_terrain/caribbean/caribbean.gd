@tool
extends Node3D

# North to south, in HexagonalRidgeHexGrid traversal order.
# P = land, W = ocean.
const Shoreline := preload("shoreline.gd")
const Segments := preload("segments.gd")
const RINGS := 6
const ROWS := [
	"PPPPPPP",
	"PPPPPPPP",
	"PPPPPPPPP",
	"PPPPPPPPPP",
	"PPPPPPPPPPP",
	"PPPPPPPPPPPP",
	"PPPPPPPPPPPPP",
	"PPPPPWWWPPPP",
	"PPPPWWWWWPW",
	"PPWWWWWWWW",
	"WWWWWWWWW",
	"WWWWWWWW",
	"WWWWWWW",
]

@export_range(0.0, 0.035, 0.005) var displacement := 0.03:
	set(value):
		displacement = value
		if is_node_ready():
			_preview()

enum Profile { SAND, ROCK, MIXED }

@export var profile := Profile.MIXED:
	set(value):
		profile = value
		if is_node_ready():
			_preview()

@export_range(0.55, 1.0, 0.01) var cliff_height := 0.70:
	set(value):
		cliff_height = value
		if is_node_ready():
			_preview()

enum Layout { AUTHORED, PROCEDURAL }

## Authored preserves the two Caribbean playas and their limestone headland.
@export var layout := Layout.AUTHORED:
	set(value):
		layout = value
		notify_property_list_changed()
		if is_node_ready():
			_preview()

@export_group("Procedural shoreline")
## Minimum (x) and maximum (y) in tile diameters.
@export var playa_length := Vector2(2.0, 8.0):
	set(value):
		playa_length = _ordered_range(value)
		_refresh_segments()

## Minimum (x) and maximum (y) in tile diameters.
@export var cliff_length := Vector2(1.0, 3.0):
	set(value):
		cliff_length = _ordered_range(value)
		_refresh_segments()

## Minimum (x) and maximum (y) in tile diameters.
@export var playa_width := Vector2(0.3, 1.0):
	set(value):
		playa_width = _ordered_range(value)
		_refresh_segments()

## Minimum (x) and maximum (y) in terrain units.
@export var cliff_height_range := Vector2(0.4, 0.9):
	set(value):
		cliff_height_range = _ordered_range(value)
		_refresh_segments()

## Total length of each blend in tile diameters.
@export_range(0.0, 2.0, 0.01) var transition_length := 0.3:
	set(value):
		transition_length = value
		_refresh_segments()

@export var shoreline_seed := 202:
	set(value):
		shoreline_seed = value
		_refresh_segments()

var segments := Segments.new()
var _coast: Curve2D
var _samples := PackedVector2Array()
var _sections := PackedVector3Array()
var _diameter: float
var _bank_tops := PackedVector3Array()
var _land := {}
var _water_side: Vector2
var _water := PackedVector3Array()
var outlines: Array[PackedVector2Array]

@onready var terrain: HexagonalRidgeHexGrid = $Terrain
@onready var banks: MeshInstance3D = $Banks


func _ready() -> void:
	terrain.set_biomes("".join(ROWS), RINGS)
	var features := terrain.get_water_feature_preview()
	outlines = Shoreline.trace(terrain.get_biome_preview_tiles(), features.shorelines)
	var geometry := terrain.get_render_geometry()
	var meshes := terrain.get_hex_meshes()
	var ground := banks.material_override as ShaderMaterial
	for mesh: SotaMesh in meshes:
		mesh.material = ground
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.material_override = preload("res://demo_terrain/caribbean/ocean.tres")

	_water = Shoreline.water_fan(geometry.water_vertices, terrain.get_divisions())
	_diameter = terrain.get_diameter()
	var tops := {}
	for triangles: PackedVector3Array in geometry.shore_banks_by_id.values():
		for vertex in triangles:
			if vertex.y > _water[0].y:
				tops[Shoreline.key(vertex)] = vertex
	_bank_tops = PackedVector3Array(tops.values())
	# Identify the wet side independent of the order of native edge pairs.
	var midpoint := (outlines[0][0] + outlines[0][1]) * 0.5
	var nearest := INF
	for index: int in features.bodies[0].tiles:
		var center: Vector3 = meshes[index].get_aabb().get_center()
		var point := Vector2(center.x, center.z)
		if midpoint.distance_to(point) < nearest:
			nearest = midpoint.distance_to(point)
			_water_side = point
	var land_meshes := {}
	for i in meshes.size():
		if not features.bodies[0].tiles.has(i):
			land_meshes[meshes[i]] = true
	for tile: MeshInstance3D in terrain.find_children("*", "MeshInstance3D", true, false):
		if land_meshes.has(tile.mesh):
			_land[tile] = tile.mesh
	_preview()


func preview_targets() -> Dictionary:
	return Shoreline.sample_targets(outlines, terrain.get_divisions(), displacement)


func _preview() -> void:
	# The preview is authored for the six-ring, six-division Caribbean grid.
	# Editing the native grid directly can replace its internal mesh nodes.
	if terrain.get_divisions() != 6 or _land.is_empty() or not is_instance_valid(_land.keys()[0]):
		push_warning("Reload the Caribbean scene after changing the native grid layout.")
		return
	var targets := preview_targets()
	_coast = Curve2D.new()
	for point: Vector2 in targets.values():
		_coast.add_point(point)
	_coast.add_point(outlines[0][-1])
	_prepare_segments()
	var coordinates := {}
	var relief := FastNoiseLite.new()
	relief.seed = 202
	relief.frequency = 4.5
	relief.fractal_octaves = 3
	var level := _water[0].y
	var surfaces := {}
	var normals := {}
	for tile: MeshInstance3D in _land:
		var original: SotaMesh = _land[tile]
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		var vertices := Shoreline.deform(original.get_vertices(), targets)
		var beach := PackedVector2Array()
		var rock := PackedVector2Array()
		for i in vertices.size():
			var vertex := vertices[i]
			var id := Shoreline.key(vertex)
			if not coordinates.has(id):
				var point := Vector2(vertex.x, vertex.z)
				var distance := point.distance_to(_coast.get_closest_point(point))
				var section := _section(point, distance)
				var roughness := relief.get_noise_2dv(point)
				var top := section.z + roughness * 0.19
				if layout == Layout.PROCEDURAL:
					top = clampf(top, cliff_height_range.x, cliff_height_range.y)
				coordinates[id] = [Vector4(distance, section.x, section.y, roughness), top]
			var uv: Vector4 = coordinates[id][0]
			beach.append(Vector2(uv.x, uv.y))
			rock.append(Vector2(uv.z, uv.w))
			var sand := Shoreline.height(uv.x, uv.y, level, vertex.y)
			var ledge: float = level + coordinates[id][1] * smoothstep(0.0, 0.14, uv.x)
			var cliff := lerpf(ledge, vertex.y, smoothstep(0.26, 0.94, uv.x))
			vertices[i].y = lerpf(sand, cliff, uv.z)
		arrays[Mesh.ARRAY_TEX_UV2] = rock
		arrays[Mesh.ARRAY_TEX_UV] = beach
		arrays[Mesh.ARRAY_VERTEX] = vertices
		surfaces[tile] = arrays
		# Accumulate area-weighted normals across tile boundaries.
		for i in range(0, vertices.size(), 3):
			var a := vertices[i]
			var normal := (vertices[i + 2] - a).cross(vertices[i + 1] - a)
			for j in 3:
				var id := Shoreline.key(vertices[i + j])
				normals[id] = normals.get(id, Vector3.ZERO) + normal
	for tile: MeshInstance3D in surfaces:
		var arrays: Array = surfaces[tile]
		var smooth := PackedVector3Array()
		for vertex: Vector3 in arrays[Mesh.ARRAY_VERTEX]:
			smooth.append(normals[Shoreline.key(vertex)].normalized())
		arrays[Mesh.ARRAY_NORMAL] = smooth
		var preview := ArrayMesh.new()
		preview.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		preview.surface_set_material(0, banks.material_override)
		tile.mesh = preview
	banks.mesh = _surface(Shoreline.slope(_coast.get_baked_points(), level, _water_side), true)
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.mesh = _surface(Shoreline.deform(_water, targets))


func _surface(vertices: PackedVector3Array, submerged := false) -> ArrayMesh:
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertex in vertices:
		if submerged:
			var point := Vector2(vertex.x, vertex.z)
			var section := _section(point)
			strip.set_uv(Vector2(0.0, section.x))
			strip.set_uv2(Vector2(section.y, 0.0))
		strip.add_vertex(vertex)
	strip.generate_normals()
	return strip.commit()


# Authored widths in terrain space. The eastern spur separates the two beaches.
static func beach_width(x: float) -> float:
	var main := smoothstep(1.3, 4.7, x) * (1.0 - smoothstep(5.85, 7.12, x))
	var east := smoothstep(7.5, 8.25, x) * (1.0 - smoothstep(9.3, 10.1, x))
	return 0.045 + 0.83 * main + 0.48 * east


func rock_weight(point: Vector2) -> float:
	match profile:
		Profile.ROCK:
			return 1.0
		Profile.SAND:
			return 0.0
	# Follow the bend of the eastern spur, tapering into both beaches.
	var axis := 7.24 + 0.32 * (point.y - 5.5)
	return 1.0 - smoothstep(0.32, 0.93, absf(point.x - axis))


func _validate_property(property: Dictionary) -> void:
	var authored := layout == Layout.AUTHORED
	if property.name in ["profile", "cliff_height"] and not authored:
		property.usage &= ~PROPERTY_USAGE_EDITOR
	if property.name in ["playa_length", "cliff_length", "playa_width", "cliff_height_range",
			"transition_length", "shoreline_seed"] and authored:
		property.usage &= ~PROPERTY_USAGE_EDITOR


func _prepare_segments() -> void:
	if layout == Layout.PROCEDURAL:
		segments.generate(_coast.get_baked_length() / _diameter, false, shoreline_seed,
				playa_length, cliff_length, playa_width, cliff_height_range,
				transition_length, _exposure)
		_samples.clear()
		_sections.clear()
		var count := ceili(_coast.get_baked_length() * 12.0 / _diameter)
		for i in count + 1:
			var offset := i * _coast.get_baked_length() / count
			_samples.append(_coast.sample_baked(offset))
			_sections.append(segments.sample(offset / _diameter))
		if segments.fallback:
			push_warning("Shoreline length cannot fit the specified ranges. Using one continuous profile.")
	else:
		segments = Segments.new()


static func _ordered_range(value: Vector2) -> Vector2:
	return Vector2(maxf(0.01, minf(value.x, value.y)), maxf(0.01, maxf(value.x, value.y)))


func _refresh_segments() -> void:
	if is_node_ready() and layout == Layout.PROCEDURAL:
		_preview()


func _section(point: Vector2, distance := 0.0) -> Vector3:
	if layout == Layout.AUTHORED:
		return Vector3(beach_width(point.x), rock_weight(point), cliff_height)
	var sample := segments.sample(_coast.get_closest_offset(point) / _diameter)
	# Inside a headland the closest point can jump between opposite banks.
	# Broaden the blend inland without moving the shoreline boundaries.
	if distance > 0.0 and distance < maxf(0.94, playa_width.y * _diameter + 0.36):
		var radius := 1.65 * distance + 0.12 * _diameter
		var weighted := Vector3.ZERO
		var total := 0.0
		for i in _samples.size():
			var d2 := point.distance_squared_to(_samples[i])
			if d2 < radius * radius:
				var weight := 1.0 - d2 / (radius * radius)
				weighted += _sections[i] * weight * weight
				total += weight * weight
		if total > 0.0:
			sample = sample.lerp(weighted / total, smoothstep(0.0, 0.22 * _diameter, distance))
	sample.x *= _diameter
	return sample


# Compare the coast to a chord spanning two tiles. A protrusion toward
# water favors rock, as does a high native bank above the water surface.
func _exposure(offset: float) -> float:
	var t := offset * _diameter
	var radius := minf(_diameter, minf(t, _coast.get_baked_length() - t))
	var point := _coast.sample_baked(t)
	var a := _coast.sample_baked(t - radius)
	var b := _coast.sample_baked(t + radius)
	var first := _coast.get_point_position(0)
	var normal := (_coast.get_point_position(1) - first).orthogonal()
	var side := signf(normal.dot(_water_side - first))
	var outward := (b - a).normalized().orthogonal() * side
	var bend := (point - (a + b) * 0.5).dot(outward) / _diameter
	var nearest := INF
	var rise := 0.0
	for top in _bank_tops:
		var distance := point.distance_squared_to(Vector2(top.x, top.z))
		if distance < nearest:
			nearest = distance
			rise = (top.y - _water[0].y) / _diameter
	return clampf(bend * 2.5 + rise - 0.36, -1.0, 1.0)
