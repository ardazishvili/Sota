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

var _land := {}
var _banks := PackedVector3Array()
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
	for vertices: PackedVector3Array in geometry.shore_banks_by_id.values():
		_banks.append_array(vertices)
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
	var targets := preview_targets()
	var coast := Curve2D.new()
	for point: Vector2 in targets.values():
		coast.add_point(point)
	coast.add_point(outlines[0][-1])
	var coordinates := {}
	for tile: MeshInstance3D in _land:
		var original: SotaMesh = _land[tile]
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		var vertices := Shoreline.deform(original.get_vertices(), targets)
		var beach := PackedVector2Array()
		for vertex in vertices:
			var id := Shoreline.key(vertex)
			if not coordinates.has(id):
				var point := Vector2(vertex.x, vertex.z)
				var distance := point.distance_to(coast.get_closest_point(point))
				coordinates[id] = Vector2(distance, beach_width(point.x))
			beach.append(coordinates[id])
		arrays[Mesh.ARRAY_TEX_UV] = beach
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_NORMAL] = original.surface_get_arrays(0)[Mesh.ARRAY_NORMAL]
		var preview := ArrayMesh.new()
		preview.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		preview.surface_set_material(0, original.material)
		tile.mesh = preview
	banks.mesh = _surface(Shoreline.deform(_banks, targets))
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	ocean.mesh = _surface(Shoreline.deform(_water, targets))


func _surface(vertices: PackedVector3Array) -> ArrayMesh:
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertex in vertices:
		strip.add_vertex(vertex)
	strip.generate_normals()
	return strip.commit()


# Authored widths in terrain space. The eastern spur separates the two beaches.
static func beach_width(x: float) -> float:
	var main := smoothstep(1.3, 4.7, x) * (1.0 - smoothstep(5.85, 7.12, x))
	var east := smoothstep(7.5, 8.25, x) * (1.0 - smoothstep(9.3, 10.1, x))
	return 0.045 + 0.83 * main + 0.48 * east
