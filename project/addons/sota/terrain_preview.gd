@tool
extends VBoxContainer

const ClimateControls = preload("res://addons/sota/climate_controls.gd")
const CLIMATE = preload("res://addons/sota/climate_palette.gd")

# Matches the native Biome enum order.
const BIOME_NAMES := ["Plain", "Hill", "Mountain", "Water"]
const BIOME_COLORS := [
	Color("#83c777"), Color("#e8bf65"), Color("#d5d9e8"), Color("#559cef"),
]

enum Mode { BIOME, CLIMATE, WATER }

const WATER_NAMES := ["Land", "Lake tiles", "Ocean tiles", "Marsh tiles"]
const WATER_COLORS := [Color("#637461"), Color("#58bbb4"), Color("#406c9f"), Color("#50866c")]
const SHORE_COLOR := Color("#f0ca83")
const RIVER_COLOR := Color("#88deff")

var _climate: bool
var _water: bool
var _snow_view: OptionButton
var _climate_controls: ClimateControls
var _counts: Container
var _count_labels: Array[Label] = []
var _message: Label
var _view: SubViewportContainer
var _viewport: SubViewport
var _camera: Camera3D
var _preview: MeshInstance3D
var _water_labels: Node3D
var _terrain: Node3D
var _refresh_pending := false
var _center := Vector3.ZERO
var _radius := 1.0
var _orbit := Vector2(0.65, 0.45)


func _init(mode: Mode = Mode.BIOME) -> void:
	_climate = mode == Mode.CLIMATE
	_water = mode == Mode.WATER
	custom_minimum_size = Vector2(0, 245)

	if _climate:
		_snow_view = OptionButton.new()
		_snow_view.add_item("Land cover")
		_snow_view.add_item("Snow cover")
		_snow_view.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		_snow_view.item_selected.connect(_change_climate_view)
		add_child(_snow_view)

	if _climate or _water:
		_counts = HFlowContainer.new()
		_counts.add_theme_constant_override("h_separation", 20)
	else:
		_counts = HBoxContainer.new()
	add_child(_counts)

	_message = Label.new()
	_message.text = "Select one ridge hex grid or polyhedron."
	_message.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(_message)

	_view = SubViewportContainer.new()
	_view.stretch = true
	_view.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_view)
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
	if _water:
		_water_labels = Node3D.new()
		_viewport.add_child(_water_labels)

	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	_preview.material_override = material

	_view.gui_input.connect(_orbit_preview)
	_viewport.size_changed.connect(_frame_camera)
	visibility_changed.connect(_queue_refresh)


func set_terrain(terrain: Node3D) -> void:
	var signal_name := "climate_overlay_changed" if _climate else "biome_preview_changed"
	if is_instance_valid(_terrain) and _terrain.is_connected(signal_name, _queue_refresh):
		_terrain.disconnect(signal_name, _queue_refresh)
	_terrain = terrain if is_instance_valid(terrain) and terrain.has_signal(signal_name) else null
	if _water and is_instance_valid(_terrain) and not _terrain.has_method("get_water_feature_preview"):
		_terrain = null
	if is_instance_valid(_terrain):
		_terrain.connect(signal_name, _queue_refresh)
	_orbit = Vector2(0.65, 0.45)
	_queue_refresh()


func _change_climate_view(_index: int) -> void:
	_queue_refresh()


func _queue_refresh() -> void:
	if not _refresh_pending and is_visible_in_tree():
		_refresh_pending = true
		_refresh.call_deferred()


func _refresh() -> void:
	_refresh_pending = false
	if not is_visible_in_tree():
		return

	_preview.mesh = null
	if _water:
		for label in _water_labels.get_children():
			_water_labels.remove_child(label)
			label.queue_free()
	var terrain_selected := is_instance_valid(_terrain)
	var tiles: Array = _terrain.call("get_biome_preview_tiles") if terrain_selected else []
	var overlay: Array = _terrain.call("get_climate_overlay") if terrain_selected and _climate else []
	var show_snow := _climate and _snow_view.selected == 1
	var ready := not tiles.is_empty() and (not _climate or overlay.size() == tiles.size())
	_counts.visible = ready
	_view.visible = ready
	_message.visible = not ready
	if _climate:
		_snow_view.visible = ready
		# Editor script reloads preserve the existing panel without running _init again.
		if not is_instance_valid(_climate_controls) or not _climate_controls.is_initialized():
			if is_instance_valid(_climate_controls):
				remove_child(_climate_controls)
				_climate_controls.queue_free()
			_climate_controls = ClimateControls.new(EditorInterface.get_editor_undo_redo())
			add_child(_climate_controls)
			move_child(_climate_controls, _snow_view.get_index() + 1)
		_climate_controls.sync(_terrain)
	if not ready:
		if not terrain_selected:
			_message.text = "Select one ridge hex grid or polyhedron."
		elif _climate and _terrain.call("get_climate_settings") == null:
			_message.text = "Assign a Climate Settings resource in the Inspector."
		else:
			_message.text = "The selected terrain has no tiles to preview."
		return

	var names: Array = BIOME_NAMES
	var palette: Array = BIOME_COLORS
	if _climate:
		names = CLIMATE.SNOW_NAMES if show_snow else CLIMATE.NAMES
		palette = CLIMATE.SNOW_COLORS if show_snow else CLIMATE.COLORS

	var water_features: Dictionary
	var water_categories := PackedInt32Array()
	var tile_centers := PackedVector3Array()
	if _water:
		names = WATER_NAMES + ["Shoreline edges", "River segments"]
		palette = WATER_COLORS + [SHORE_COLOR, RIVER_COLOR]
		water_features = _terrain.call("get_water_feature_preview")
		water_categories.resize(tiles.size())
		tile_centers.resize(tiles.size())
		for body: Dictionary in water_features.bodies:
			for tile_index: int in body.tiles:
				water_categories[tile_index] = 2 if body.ocean else 1
		for basin: Dictionary in water_features.get("basins", []):
			for tile_index: int in basin.tiles:
				water_categories[tile_index] = 3 if basin.marsh else 1

	var counts := PackedInt32Array()
	counts.resize(names.size())
	var vertices := PackedVector3Array()
	var colors := PackedColorArray()
	var bounds := AABB()
	var has_bounds := false
	for tile_index in tiles.size():
		var tile: Array = tiles[tile_index]
		var category: int = tile[0]
		var points: PackedVector3Array = tile[1]
		if _climate:
			var climate: Dictionary = overlay[tile_index]
			category = climate.land_cover
			if show_snow and category != 0:
				category = 2 if climate.snow_covered else 1
		elif _water:
			category = water_categories[tile_index]
		counts[category] += 1
		if points.size() < 3:
			continue

		var center := Vector3.ZERO
		for point in points:
			center += point
			bounds = bounds.expand(point) if has_bounds else AABB(point, Vector3.ZERO)
			has_bounds = true
		center /= points.size()
		if _water:
			tile_centers[tile_index] = center

		# Inset each tile slightly so adjacent tiles of the same biome remain distinct.
		for index in range(1, points.size() - 1):
			for point in [points[0], points[index], points[index + 1]]:
				vertices.append(center.lerp(point, 0.94))
				colors.append(palette[category])

	if _water:
		counts[WATER_NAMES.size()] = water_features.shorelines.size() >> 1
		counts[WATER_NAMES.size() + 1] = water_features.rivers.size() >> 1
	_update_counts(names, palette, counts)

	if not vertices.is_empty():
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_COLOR] = colors
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		_center = bounds.get_center()
		_radius = maxf(bounds.size.length() * 0.5, 0.1)
		if _water:
			_draw_water_features(mesh, tiles, tile_centers, water_features)
		_preview.mesh = mesh
		_frame_camera()


func _draw_water_features(mesh: ArrayMesh, tiles: Array, centers: PackedVector3Array, features: Dictionary) -> void:
	var vertices := PackedVector3Array()
	var colors := PackedColorArray()
	var globe := _terrain.is_class("Polyhedron")
	var lift := _radius * 0.002
	var shores: PackedInt32Array = features.shorelines
	for index in range(0, shores.size(), 2):
		var points: PackedVector3Array = tiles[shores[index]][1]
		var edge := _edge_toward(points, centers[shores[index + 1]])
		for point in [points[edge], points[(edge + 1) % points.size()]]:
			vertices.append(_lift(point, lift, globe))
			colors.append(SHORE_COLOR)

	var rivers: PackedInt32Array = features.rivers
	for index in range(0, rivers.size(), 2):
		var upstream := rivers[index]
		var downstream := rivers[index + 1]
		var points: PackedVector3Array = tiles[upstream][1]
		var edge := _edge_toward(points, centers[downstream])
		var crossing := (points[edge] + points[(edge + 1) % points.size()]) * 0.5
		for point in [centers[upstream], crossing, crossing, centers[downstream]]:
			vertices.append(_lift(point, lift * 2.0, globe))
			colors.append(RIVER_COLOR)

	if not vertices.is_empty():
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_COLOR] = colors
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_LINES, arrays)

	for body: Dictionary in features.bodies:
		var ids: PackedInt32Array = body.tiles
		var mean := Vector3.ZERO
		for id in ids:
			mean += centers[id]
		mean /= ids.size()
		var anchor := centers[ids[0]]
		for id in ids:
			if centers[id].distance_squared_to(mean) < anchor.distance_squared_to(mean):
				anchor = centers[id]
		var label := Label3D.new()
		label.text = body.name
		label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		label.font_size = 24
		label.pixel_size = _radius * 0.003
		label.position = _lift(anchor, lift * 6.0, globe)
		_water_labels.add_child(label)


func _edge_toward(points: PackedVector3Array, target: Vector3) -> int:
	var best := 0
	var distance := INF
	for index in points.size():
		var midpoint := (points[index] + points[(index + 1) % points.size()]) * 0.5
		var candidate := midpoint.distance_squared_to(target)
		if candidate < distance:
			distance = candidate
			best = index
	return best


func _lift(point: Vector3, amount: float, globe: bool) -> Vector3:
	return point + (point.normalized() if globe else Vector3.UP) * amount


func _update_counts(names: Array, palette: Array, counts: PackedInt32Array) -> void:
	while _count_labels.size() < names.size():
		var label := Label.new()
		if not _climate:
			label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		_counts.add_child(label)
		_count_labels.append(label)

	for index in _count_labels.size():
		var label := _count_labels[index]
		label.visible = index < names.size()
		if label.visible:
			label.text = "%s  %d" % [names[index], counts[index]]
			label.add_theme_color_override("font_color", palette[index])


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
