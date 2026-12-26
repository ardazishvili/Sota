@tool
extends Node3D

# North to south, in HexagonalRidgeHexGrid traversal order.
# P = land, W = ocean.
const Shoreline := preload("shoreline.gd")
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
	var coast := Curve2D.new()
	for point: Vector2 in targets.values():
		coast.add_point(point)
	coast.add_point(outlines[0][-1])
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
				var distance := point.distance_to(coast.get_closest_point(point))
				var amount := rock_weight(point)
				var roughness := relief.get_noise_2dv(point)
				coordinates[id] = Vector4(distance, beach_width(point.x), amount, roughness)
			var uv: Vector4 = coordinates[id]
			beach.append(Vector2(uv.x, uv.y))
			rock.append(Vector2(uv.z, uv.w))
			var sand := Shoreline.height(uv.x, uv.y, level, vertex.y)
			var ledge := level + (cliff_height + 0.19 * uv.w) * smoothstep(0.0, 0.14, uv.x)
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
	banks.mesh = _surface(Shoreline.slope(coast.get_baked_points(), level, _water_side), true)
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.mesh = _surface(Shoreline.deform(_water, targets))


func _surface(vertices: PackedVector3Array, submerged := false) -> ArrayMesh:
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertex in vertices:
		if submerged:
			var point := Vector2(vertex.x, vertex.z)
			strip.set_uv(Vector2(0.0, beach_width(point.x)))
			strip.set_uv2(Vector2(rock_weight(point), 0.0))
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
