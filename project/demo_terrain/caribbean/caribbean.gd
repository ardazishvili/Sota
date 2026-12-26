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

	# Keep the native vertical banks and straight hex edges for the baseline.
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertices: PackedVector3Array in geometry.shore_banks_by_id.values():
		for vertex in vertices:
			strip.add_vertex(vertex)
	strip.generate_normals()
	banks.mesh = strip.commit()
