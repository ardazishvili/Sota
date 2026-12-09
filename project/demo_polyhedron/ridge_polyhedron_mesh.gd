extends RidgePolyhedron


@onready var _water_surface: MeshInstance3D = $"../water_sphere"


func _ready() -> void:
	biome_preview_changed.connect(_update_water_level)
	_update_water_level()


func _update_water_level() -> void:
	var surface := _water_surface.mesh as SphereMesh
	var radius := 1.0 + get_ridge_bottom_offset()
	_water_surface.visible = radius > 0.0
	if _water_surface.visible:
		surface.radius = radius
		surface.height = radius * 2.0


# Called every frame. 'delta' is the elapsed time since the previous frame.
func _process(delta: float) -> void:
	rotate(Vector3(0, 1, 0), delta)
