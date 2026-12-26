@tool
extends Node3D

# North to south, in HexagonalRidgeHexGrid traversal order.
# P = land, W = ocean.
const Shoreline := preload("shoreline.gd")
const CAPTIONS := ["Native", "Arcs", "Chaikin ×1", "Chaikin ×2", "Catmull–Rom", "Smoothed SDF"]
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

@export_enum("B1 Native", "B2 Arcs", "B3 Chaikin ×1", "B3 Chaikin ×2", "B4 Catmull–Rom", "B5 Smoothed SDF") var shoreline_mode := 0:
	set(value):
		shoreline_mode = value
		if is_node_ready():
			_preview()

@export_range(0.25, 0.40, 0.01) var corner_trim := 0.33:
	set(value):
		corner_trim = value
		if is_node_ready():
			_preview()

var _land := {}
var _banks := PackedVector3Array()
var _water := PackedVector3Array()
var _native_water: Mesh
var outlines: Array[PackedVector2Array]

@onready var terrain: HexagonalRidgeHexGrid = $Terrain
@onready var banks: MeshInstance3D = $Banks


func _ready() -> void:
	terrain.set_biomes("".join(ROWS), RINGS)
	var features := terrain.get_water_feature_preview()
	outlines = Shoreline.trace(terrain.get_biome_preview_tiles(), features.shorelines)
	var geometry := terrain.get_render_geometry()
	var meshes := terrain.get_hex_meshes()
	var water_centers := PackedVector2Array()
	for index: int in features.bodies[0].tiles:
		var center: Vector3 = meshes[index].get_aabb().get_center()
		water_centers.append(Vector2(center.x, center.z))

	var ground := banks.material_override as ShaderMaterial
	ground.set_shader_parameter("water_centers", water_centers)
	ground.set_shader_parameter("water_count", water_centers.size())
	for mesh: SotaMesh in meshes:
		mesh.material = ground
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.material_override = preload("res://demo_terrain/caribbean/ocean.tres")

	_native_water = ocean.mesh
	_water = Shoreline.water_fan(geometry.water_vertices, terrain.get_divisions())
	for vertices: PackedVector3Array in geometry.shore_banks_by_id.values():
		_banks.append_array(vertices)
	var coastal := {}
	for i in range(0, features.shorelines.size(), 2):
		coastal[meshes[features.shorelines[i]]] = true
	for tile: MeshInstance3D in terrain.find_children("*", "MeshInstance3D", true, false):
		if coastal.has(tile.mesh):
			_land[tile] = tile.mesh
	_preview()


func preview_targets() -> Dictionary:
	var divisions := terrain.get_divisions()
	match shoreline_mode:
		1:
			return Shoreline.arcs(outlines, divisions, corner_trim)
		2, 3:
			var sampler := Shoreline.chaikin.bind(shoreline_mode - 1)
			return Shoreline.sample_targets(outlines, divisions, sampler)
		4:
			return Shoreline.sample_targets(outlines, divisions, Shoreline.catmull_rom)
		5:
			return Shoreline.sample_targets(outlines, divisions, Shoreline.smooth_field)
	return {}


func _preview() -> void:
	$Caption.text = "%d   %s" % [shoreline_mode + 1, CAPTIONS[shoreline_mode]]
	var targets := preview_targets()
	# Keep native meshes and their smoothed normals intact across comparisons.
	for tile: MeshInstance3D in _land:
		var original: SotaMesh = _land[tile]
		if targets.is_empty():
			tile.mesh = original
			continue
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = Shoreline.deform(original.get_vertices(), targets)
		arrays[Mesh.ARRAY_NORMAL] = original.surface_get_arrays(0)[Mesh.ARRAY_NORMAL]
		var preview := ArrayMesh.new()
		preview.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		preview.surface_set_material(0, original.material)
		tile.mesh = preview
	banks.mesh = _surface(Shoreline.deform(_banks, targets))
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.mesh = _native_water if targets.is_empty() else _surface(Shoreline.deform(_water, targets))


func _surface(vertices: PackedVector3Array) -> ArrayMesh:
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertex in vertices:
		strip.add_vertex(vertex)
	strip.generate_normals()
	return strip.commit()
