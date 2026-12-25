@tool
extends SubViewportContainer

const TerrainCase = preload("res://addons/sota/terrain_case.gd")
const Preview = preload("res://addons/sota/terrain_preview.gd")
const Climate = preload("res://addons/sota/climate_palette.gd")
const HIGHLIGHT := Color("ff9f3f")

var _viewport := SubViewport.new()
var _camera := Camera3D.new()
var _overlay := Control.new()
var _grid: RidgeHexGrid
var _data: Dictionary
var _step := -1
var _tiles := {}
var _colors := {}
var _water_tiles := PackedInt32Array()
var _affected := []
var _finding := {}
var _bounds := AABB()
var _target := Vector3.ZERO
var _radius := 1.0
var _zoom := 1.0
var _orbit := Vector2(0.35, 0.85)


func _init() -> void:
	stretch = true
	_viewport.own_world_3d = true
	_viewport.transparent_bg = true
	add_child(_viewport)
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	_viewport.add_child(_camera)
	_camera.make_current()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-55, -35, 0)
	_viewport.add_child(light)
	_overlay.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_overlay)
	_overlay.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_overlay.draw.connect(_draw_markers)
	_viewport.size_changed.connect(_frame_camera)
	gui_input.connect(_navigate)


func clear() -> void:
	if is_instance_valid(_grid):
		_grid.free()
	_grid = null
	_step = -1
	_tiles.clear()
	_colors.clear()
	_water_tiles.clear()
	_affected.clear()
	_finding = {}
	_overlay.queue_redraw()


func load_case(data: Dictionary) -> Array:
	clear()
	_data = data
	var report := TerrainCase.new(_viewport).run(data, false, true)
	_grid = report.grid
	_step = report.steps.size() - 1
	_orbit = Vector2(0.35, 0.85)
	return report.steps


func show_step(step: int, finding: Dictionary) -> void:
	if step != _step:
		clear()
		var prefix := _data.duplicate()
		prefix.edits = _data.edits.slice(0, step)
		var report := TerrainCase.new(_viewport).run(prefix, false, true)
		_grid = report.grid
		_step = step
	if _tiles.is_empty():
		_prepare_grid()
	_finding = finding
	_affected = finding.get("tiles", []).duplicate()
	for segment in finding.get("segments", []):
		_affected.append_array(segment)
	var focus := AABB()
	var found := false
	for id in _tiles:
		var mesh: PrimitiveMesh = _tiles[id]
		var selected: bool = id in _affected
		mesh.material.albedo_color = HIGHLIGHT if selected else _colors[id]
		if selected:
			focus = focus.merge(mesh.get_aabb()) if found else mesh.get_aabb()
			found = true
	if found:
		_frame(focus)
	else:
		fit_grid()


func _prepare_grid() -> void:
	var geometry := _grid.get_render_geometry()
	if geometry.is_empty():
		return
	_water_tiles = geometry.water_tile_ids
	var meshes := _grid.get_hex_meshes()
	var biomes := _grid.get_biome_preview_tiles()
	var covers: PackedInt32Array = _grid.get_native_land_cover_fields().get("land_cover", PackedInt32Array())
	for index in geometry.tile_ids.size():
		var id: int = geometry.tile_ids[index]
		var mesh: PrimitiveMesh = meshes[index]
		_tiles[id] = mesh
		_colors[id] = Preview.BIOME_COLORS[biomes[index][0]]
		if index < covers.size():
			_colors[id] = Climate.COLORS[covers[index]]
		var material := StandardMaterial3D.new()
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
		material.roughness = 1.0
		mesh.material = material
		_bounds = mesh.get_aabb() if index == 0 else _bounds.merge(mesh.get_aabb())


func fit_grid() -> void:
	_frame(_bounds)


func _frame(bounds: AABB) -> void:
	_target = bounds.get_center()
	_radius = maxf(bounds.size.length() / 2, 0.01)
	_zoom = 1.0
	_frame_camera()


func _frame_camera() -> void:
	var aspect := maxf(_viewport.size.x, 1.0) / maxf(_viewport.size.y, 1.0)
	_camera.size = 2.3 * _radius * _zoom / minf(aspect, 1.0)
	var distance := maxf(_bounds.size.length(), _radius) * 2.0
	_camera.near = distance * 0.001
	_camera.far = distance * 2.0
	var direction := Vector3(sin(_orbit.x) * cos(_orbit.y), sin(_orbit.y), cos(_orbit.x) * cos(_orbit.y))
	_camera.look_at_from_position(_target + direction * distance, _target)
	_overlay.queue_redraw()


func _navigate(event: InputEvent) -> void:
	if event is InputEventMouseMotion and event.button_mask & MOUSE_BUTTON_MASK_LEFT:
		_orbit.x -= event.relative.x * 0.01
		_orbit.y = clampf(_orbit.y + event.relative.y * 0.01, 0.05, 1.55)
	elif event is InputEventMouseButton and event.pressed \
			and event.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		_zoom = clampf(_zoom * (0.85 if event.button_index == MOUSE_BUTTON_WHEEL_UP else 1.0 / 0.85), 0.1, 10.0)
	else:
		return
	accept_event()
	_frame_camera()


func _draw_markers() -> void:
	# Submerged tiles are hidden by the native renderer, so their material is invisible.
	for id in _affected:
		if id in _water_tiles:
			var center := _camera.unproject_position(_tiles[id].get_aabb().get_center())
			_overlay.draw_arc(center, 10.0, 0, TAU, 32, HIGHLIGHT, 3.0, true)
	for segment in _finding.get("segments", []):
		if _tiles.has(segment[0]) and _tiles.has(segment[1]):
			var start := _camera.unproject_position(_tiles[segment[0]].get_aabb().get_center())
			var end := _camera.unproject_position(_tiles[segment[1]].get_aabb().get_center())
			_overlay.draw_line(start, end, Color.WHITE, 2.0)
			_overlay.draw_circle(end, 4.0, Color.WHITE)
	if _finding.has("location"):
		var point: Array = _finding.location
		var position := _camera.unproject_position(Vector3(point[0], point[1], point[2]))
		_overlay.draw_circle(position, 5.0, Color.WHITE)
