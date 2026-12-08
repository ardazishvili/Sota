@tool
extends Node3D

## Small, reusable low-poly plants for the climate-zones demonstration.
## The simple primitive meshes keep these assets lightweight and editable.
@export_enum("Broadleaf", "Acacia", "Cactus") var model: int = 0

const BARK := Color("68452f")
const LEAF := Color("477b3d")
const LIGHT_LEAF := Color("6f9b45")
const DRY_LEAF := Color("9b9b42")
const CACTUS := Color("4d9361")


func _ready() -> void:
	if get_child_count() > 0:
		return
	match model:
		0: _build_broadleaf()
		1: _build_acacia()
		2: _build_cactus()


func _build_broadleaf() -> void:
	_cylinder(Vector3(0, 0.62, 0), 0.09, 0.11, 1.24, BARK, 6)
	_cone(Vector3(0, 1.45, 0), 0.62, 1.12, LEAF, 7)
	_cone(Vector3(0, 1.92, 0), 0.45, 0.88, LIGHT_LEAF, 7)
	_sphere(Vector3(0.27, 1.55, 0.12), 0.32, LIGHT_LEAF, 6, 4)
	_sphere(Vector3(-0.25, 1.68, -0.08), 0.3, LEAF, 6, 4)


func _build_acacia() -> void:
	_cylinder(Vector3(0, 0.67, 0), 0.08, 0.13, 1.34, BARK, 6)
	_cylinder(Vector3(0.22, 1.1, 0), 0.045, 0.045, 0.55, BARK, 5, Vector3(0, 0, -0.8))
	_cylinder(Vector3(-0.2, 1.07, 0), 0.045, 0.045, 0.52, BARK, 5, Vector3(0, 0, 0.75))
	_cylinder(Vector3(0, 1.22, 0.23), 0.04, 0.04, 0.48, BARK, 5, Vector3(0.9, 0, 0))
	_sphere(Vector3(0, 1.58, 0), 0.55, DRY_LEAF, 7, 3)
	_sphere(Vector3(0.2, 1.52, 0.1), 0.38, LIGHT_LEAF, 6, 3)
	_sphere(Vector3(-0.23, 1.54, -0.1), 0.37, DRY_LEAF, 6, 3)


func _build_cactus() -> void:
	_cylinder(Vector3(0, 0.65, 0), 0.2, 0.2, 1.3, CACTUS, 7)
	_cylinder(Vector3(-0.3, 0.67, 0), 0.12, 0.12, 0.75, CACTUS, 7, Vector3(0, 0, 1.15))
	_cylinder(Vector3(-0.62, 0.94, 0), 0.12, 0.12, 0.55, CACTUS, 7)
	_cylinder(Vector3(0.3, 0.86, 0), 0.12, 0.12, 0.65, CACTUS, 7, Vector3(0, 0, -1.15))
	_cylinder(Vector3(0.58, 1.14, 0), 0.12, 0.12, 0.55, CACTUS, 7)


func _material(color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 1.0
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	return material


func _cylinder(position: Vector3, top: float, bottom: float, height: float, color: Color,
		segments: int, rotation: Vector3 = Vector3.ZERO) -> void:
	var mesh := CylinderMesh.new()
	mesh.top_radius = top
	mesh.bottom_radius = bottom
	mesh.height = height
	mesh.radial_segments = segments
	mesh.rings = 1
	_add_mesh(mesh, position, color, rotation)


func _cone(position: Vector3, radius: float, height: float, color: Color, segments: int) -> void:
	var mesh := CylinderMesh.new()
	mesh.top_radius = 0.001
	mesh.bottom_radius = radius
	mesh.height = height
	mesh.radial_segments = segments
	_add_mesh(mesh, position, color)


func _sphere(position: Vector3, radius: float, color: Color, segments: int, rings: int) -> void:
	var mesh := SphereMesh.new()
	mesh.radius = radius
	mesh.height = radius * 2.0
	mesh.radial_segments = segments
	mesh.rings = rings
	_add_mesh(mesh, position, color)


func _add_mesh(mesh: PrimitiveMesh, position: Vector3, color: Color,
		rotation: Vector3 = Vector3.ZERO) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = position
	instance.rotation = rotation
	instance.material_override = _material(color)
	add_child(instance)
