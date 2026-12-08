@tool
extends EditorPlugin

# Matches the native Biome enum order.
const BIOME_NAMES := ["Plain", "Hill", "Mountain", "Water"]
const BIOME_COLORS := [
	Color("#83c777"), Color("#e8bf65"), Color("#d5d9e8"), Color("#559cef"),
]

var _panel: VBoxContainer
var _counts: HBoxContainer
var _count_labels: Array[Label] = []
var _message: Label
var _view: SubViewportContainer
var _viewport: SubViewport
var _camera: Camera3D
var _preview: MeshInstance3D
var _terrain: Node3D
var _refresh_pending := false
var _center := Vector3.ZERO
var _radius := 1.0
var _orbit := Vector2(0.65, 0.45)


func _enter_tree() -> void:
	_panel = VBoxContainer.new()
	_panel.custom_minimum_size = Vector2(0, 245)
	_counts = HBoxContainer.new()
	_panel.add_child(_counts)
	for biome in BIOME_NAMES.size():
		var label := Label.new()
		label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		label.add_theme_color_override("font_color", BIOME_COLORS[biome])
		_counts.add_child(label)
		_count_labels.append(label)

	_message = Label.new()
	_message.text = "Select one ridge hex grid or polyhedron."
	_message.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_panel.add_child(_message)

	_view = SubViewportContainer.new()
	_view.stretch = true
	_view.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_panel.add_child(_view)
	_viewport = SubViewport.new()
	_viewport.own_world_3d = true
	_viewport.transparent_bg = true
	_view.add_child(_viewport)

	_camera = Camera3D.new()
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	_viewport.add_child(_camera)
	_camera.make_current()

	_preview = MeshInstance3D.new()
	_viewport.add_child(_preview)

	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	_preview.material_override = material

	_view.gui_input.connect(_orbit_preview)
	_viewport.size_changed.connect(_frame_camera)
	_panel.visibility_changed.connect(_queue_refresh)
	add_control_to_bottom_panel(_panel, "Biome Preview")
	get_editor_interface().get_selection().selection_changed.connect(_selection_changed)
	_selection_changed()


func _exit_tree() -> void:
	get_editor_interface().get_selection().selection_changed.disconnect(_selection_changed)
	_set_terrain(null)
	remove_control_from_bottom_panel(_panel)
	_panel.queue_free()
	_panel = null
	_count_labels.clear()


func _selection_changed() -> void:
	var selected := get_editor_interface().get_selection().get_selected_nodes()
	var terrain: Node3D
	if selected.size() == 1 and selected[0] is Node3D:
		var candidate := selected[0] as Node3D
		if candidate.has_method("get_biome_preview_tiles") and candidate.has_signal("biome_preview_changed"):
			terrain = candidate
	_set_terrain(terrain)


func _set_terrain(terrain: Node3D) -> void:
	if is_instance_valid(_terrain):
		_terrain.disconnect("biome_preview_changed", _queue_refresh)
	_terrain = terrain
	if is_instance_valid(_terrain):
		_terrain.connect("biome_preview_changed", _queue_refresh)
	_orbit = Vector2(0.65, 0.45)
	_queue_refresh()


func _queue_refresh() -> void:
	if not _refresh_pending and is_instance_valid(_panel) and _panel.is_visible_in_tree():
		_refresh_pending = true
		_refresh.call_deferred()


func _refresh() -> void:
	_refresh_pending = false
	if not is_instance_valid(_panel) or not _panel.is_visible_in_tree():
		return

	var has_terrain := is_instance_valid(_terrain)
	_counts.visible = has_terrain
	_message.visible = not has_terrain
	_view.visible = has_terrain
	_preview.mesh = null
	if not has_terrain:
		return

	var counts := [0, 0, 0, 0]
	var vertices := PackedVector3Array()
	var colors := PackedColorArray()
	var bounds := AABB()
	var has_bounds := false
	for tile: Array in _terrain.call("get_biome_preview_tiles"):
		var biome: int = tile[0]
		var points: PackedVector3Array = tile[1]
		counts[biome] += 1
		if points.size() < 3:
			continue

		var center := Vector3.ZERO
		for point in points:
			center += point
			bounds = bounds.expand(point) if has_bounds else AABB(point, Vector3.ZERO)
			has_bounds = true
		center /= points.size()

		# Inset each tile slightly so adjacent tiles of the same biome remain distinct.
		for index in range(1, points.size() - 1):
			for point in [points[0], points[index], points[index + 1]]:
				vertices.append(center.lerp(point, 0.94))
				colors.append(BIOME_COLORS[biome])

	for biome in BIOME_NAMES.size():
		_count_labels[biome].text = "%s  %d" % [BIOME_NAMES[biome], counts[biome]]

	if not vertices.is_empty():
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_COLOR] = colors
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		_preview.mesh = mesh
		_center = bounds.get_center()
		_radius = maxf(bounds.size.length() * 0.5, 0.1)
		_frame_camera()


func _frame_camera() -> void:
	if not is_instance_valid(_terrain) or not is_instance_valid(_camera):
		return
	var viewport_size := Vector2(_viewport.size)
	var aspect := maxf(viewport_size.x, 1.0) / maxf(viewport_size.y, 1.0)
	_camera.size = 2.15 * _radius / minf(aspect, 1.0)
	_camera.near = _radius * 0.05
	_camera.far = _radius * 6.0
	if _terrain.is_class("Polyhedron"):
		var direction := Vector3(sin(_orbit.x) * cos(_orbit.y), sin(_orbit.y), cos(_orbit.x) * cos(_orbit.y))
		_camera.position = _center + direction * _radius * 3.0
		_camera.look_at(_center)
	else:
		_camera.position = _center + Vector3.UP * _radius * 3.0
		_camera.look_at(_center, Vector3.FORWARD)


func _orbit_preview(event: InputEvent) -> void:
	if not is_instance_valid(_terrain) or not _terrain.is_class("Polyhedron"):
		return
	if event is InputEventMouseMotion and event.button_mask & MOUSE_BUTTON_MASK_LEFT:
		_orbit.x -= event.relative.x * 0.01
		_orbit.y = clampf(_orbit.y + event.relative.y * 0.01, -1.5, 1.5)
		_frame_camera()
