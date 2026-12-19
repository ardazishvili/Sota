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

const TEMPERATURE_COLORS := [Color("#3869b5"), Color("#f3df9c"), Color("#b73326")]
const MOISTURE_COLORS := [Color("#b5783c"), Color("#dce8de"), Color("#176b79")]
const PRECIPITATION_COLORS := [Color("#ece9e1"), Color("#81c4e7"), Color("#2451a0")]
const NO_CLIMATE_COLOR := Color("#657081")

const WATER_COLORS := [Color("#637461"), Color("#58bbb4"), Color("#406c9f"), Color("#50866c")]
const SHORE_COLOR := Color("#f0ca83")
const RIVER_COLOR := Color("#88deff")
const RUNOFF_COLORS := [Color("#a58b5e"), Color("#65a2b3"), Color("#264d86")]
const DRAINAGE_COLOR := Color("#f7faff")
const GENERATED_LAKE_COLOR := Color("#47a6d9")
const MARSH_COLOR := Color("#849f4e")
const OVERFLOW_COLOR := Color("#ffa140")

var _climate: bool
var _water: bool
var _climate_controls: ClimateControls
var _map_row: HBoxContainer
var _scalar_views: Array[SubViewportContainer] = []
var _scalar_cameras: Array[Camera3D] = []
var _scalar_maps: Array[MeshInstance3D] = []
var _counts: Container
var _count_labels: Array[Label] = []
var _message: Label
var _view: SubViewportContainer
var _viewport: SubViewport
var _camera: Camera3D
var _preview: MeshInstance3D
var _water_labels: Node3D
var _river_width_slider: HSlider
var _river_width_value: Label
var _river_density_slider: HSlider
var _river_length_slider: HSlider
var _terrain: Node3D
var _refresh_pending := false
var _center := Vector3.ZERO
var _radius := 1.0
var _orbit := Vector2(0.65, 0.45)


func _init(mode: Mode = Mode.BIOME) -> void:
	_climate = mode == Mode.CLIMATE
	_water = mode == Mode.WATER
	custom_minimum_size = Vector2(0, 245)

	if not _climate:
		if _water:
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
		var width_row := HBoxContainer.new()
		var width_label := Label.new()
		width_label.text = "River width"
		width_row.add_child(width_label)
		_river_width_slider = HSlider.new()
		_river_width_slider.min_value = 0.5
		_river_width_slider.max_value = 4.0
		_river_width_slider.step = 0.1
		_river_width_slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		_river_width_slider.value_changed.connect(_set_river_width)
		width_row.add_child(_river_width_slider)
		_river_width_value = Label.new()
		_river_width_value.custom_minimum_size.x = 40
		width_row.add_child(_river_width_value)
		add_child(width_row)
		_river_density_slider = _add_water_slider("River density", 0.25, 4.0, 0.05, _set_river_density)
		_river_length_slider = _add_water_slider("River length (tiles)", 2, 32, 1, _set_river_length)

	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	_preview.material_override = material

	_view.gui_input.connect(_orbit_preview)
	_viewport.size_changed.connect(_frame_camera)
	visibility_changed.connect(_queue_refresh)


func _create_climate_maps() -> void:
	# An open editor panel may still have the selector from before a script reload.
	for child in get_children():
		if child is OptionButton:
			remove_child(child)
			child.queue_free()
	_map_row = HBoxContainer.new()
	_map_row.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_map_row)
	remove_child(_view)
	_add_map_column("Land cover", _view)
	_add_scalar_map("Temperature · Cold 0 → Hot 1", _preview.material_override)
	_add_scalar_map("Moisture · Dry 0 → Wet 1", _preview.material_override)


func _add_map_column(title: String, view: SubViewportContainer) -> void:
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_map_row.add_child(column)
	var label := Label.new()
	label.text = title
	label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	column.add_child(label)
	column.add_child(view)


func _add_scalar_map(title: String, material: Material) -> void:
	var view := SubViewportContainer.new()
	view.stretch = true
	view.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_add_map_column(title, view)
	var viewport := SubViewport.new()
	viewport.own_world_3d = true
	viewport.transparent_bg = true
	view.add_child(viewport)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	viewport.add_child(camera)
	camera.make_current()
	var mesh := MeshInstance3D.new()
	mesh.material_override = material
	viewport.add_child(mesh)
	_scalar_views.append(view)
	_scalar_cameras.append(camera)
	_scalar_maps.append(mesh)
	view.gui_input.connect(_orbit_preview)
	viewport.size_changed.connect(_frame_camera)


func set_terrain(terrain: Node3D) -> void:
	var signal_name := "climate_overlay_changed" if _climate else "biome_preview_changed"
	if is_instance_valid(_terrain) and _terrain.is_connected(signal_name, _queue_refresh):
		_terrain.disconnect(signal_name, _queue_refresh)
	if _climate and is_instance_valid(_terrain) and _terrain.has_signal("biome_preview_changed"):
		if _terrain.is_connected("biome_preview_changed", _queue_refresh):
			_terrain.disconnect("biome_preview_changed", _queue_refresh)
	if _water and is_instance_valid(_terrain) and _terrain.has_signal("climate_overlay_changed"):
		if _terrain.is_connected("climate_overlay_changed", _queue_refresh):
			_terrain.disconnect("climate_overlay_changed", _queue_refresh)
	if _water and is_instance_valid(_terrain) and _terrain.has_signal("authored_rivers_changed"):
		if _terrain.is_connected("authored_rivers_changed", _queue_refresh):
			_terrain.disconnect("authored_rivers_changed", _queue_refresh)
	_terrain = terrain if is_instance_valid(terrain) and terrain.has_signal(signal_name) else null
	if _water and is_instance_valid(_terrain) and not _terrain.has_method("get_water_feature_preview"):
		_terrain = null
	if is_instance_valid(_terrain):
		_terrain.connect(signal_name, _queue_refresh)
		if _climate and _terrain.has_method("get_local_moisture_fields"):
			_terrain.connect("biome_preview_changed", _queue_refresh)
		if _water and _terrain.has_method("get_drainage_fields") and _terrain.has_signal("climate_overlay_changed"):
			_terrain.connect("climate_overlay_changed", _queue_refresh)
		if _water and _terrain.has_signal("authored_rivers_changed"):
			_terrain.connect("authored_rivers_changed", _queue_refresh)
		if _water:
			_sync_river_controls()
	_orbit = Vector2(0.65, 0.45)
	_queue_refresh()


func _sync_river_controls() -> void:
	if _terrain.has_method("get_river_width_scale"):
		_river_width_slider.set_value_no_signal(_terrain.call("get_river_width_scale"))
		_update_river_width_label(_river_width_slider.value)
	if _terrain.has_method("get_river_density"):
		_river_density_slider.set_value_no_signal(_terrain.call("get_river_density"))
	if _terrain.has_method("get_river_length"):
		_river_length_slider.set_value_no_signal(8.0 * float(_terrain.call("get_river_length")))


func _set_river_width(value: float) -> void:
	_update_river_width_label(value)
	if is_instance_valid(_terrain) and _terrain.has_method("set_river_width_scale"):
		_terrain.call("set_river_width_scale", value)


func _update_river_width_label(value: float) -> void:
	_river_width_value.text = "%.1fx" % value


func _add_water_slider(title: String, minimum: float, maximum: float, step: float,
		callback: Callable) -> HSlider:
	var row := HBoxContainer.new()
	var label := Label.new()
	label.text = title
	row.add_child(label)
	var slider := HSlider.new()
	slider.min_value = minimum
	slider.max_value = maximum
	slider.step = step
	slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	slider.value_changed.connect(callback)
	row.add_child(slider)
	add_child(row)
	return slider


func _set_river_density(value: float) -> void:
	if is_instance_valid(_terrain) and _terrain.has_method("set_river_density"):
		_terrain.call("set_river_density", value)


func _set_river_length(value: float) -> void:
	if is_instance_valid(_terrain) and _terrain.has_method("set_river_length"):
		_terrain.call("set_river_length", value / 8.0)


func _queue_refresh() -> void:
	if not _refresh_pending and is_visible_in_tree():
		_refresh_pending = true
		_refresh.call_deferred()


func _refresh() -> void:
	_refresh_pending = false
	if not is_visible_in_tree():
		return

	_preview.mesh = null
	for scalar_map in _scalar_maps:
		scalar_map.mesh = null
	if _water:
		for label in _water_labels.get_children():
			_water_labels.remove_child(label)
			label.queue_free()
	var terrain_selected := is_instance_valid(_terrain)
	var tiles: Array = _terrain.call("get_biome_preview_tiles") if terrain_selected else []
	var overlay: Array = _terrain.call("get_climate_overlay") if terrain_selected and _climate else []
	var partial_climate := false
	var atmosphere_available := false
	var local_moisture_available := false
	var land_cover_available := false
	if _climate and terrain_selected and _terrain.has_method("get_temperature_field"):
		var field: PackedFloat32Array = _terrain.call("get_temperature_field")
		if not tiles.is_empty() and field.size() == tiles.size():
			partial_climate = true
			overlay = []
			var atmospheric_fields: Dictionary = _terrain.call("get_atmospheric_fields") \
					if _terrain.has_method("get_atmospheric_fields") else {}
			var humidity: PackedFloat32Array = atmospheric_fields.get("moisture", PackedFloat32Array())
			var rainfall: PackedFloat32Array = atmospheric_fields.get("precipitation", PackedFloat32Array())
			atmosphere_available = humidity.size() == tiles.size() and rainfall.size() == tiles.size()
			var local_fields: Dictionary = {}
			if _terrain.has_method("get_native_land_cover_fields"):
				local_fields = _terrain.call("get_native_land_cover_fields")
				if local_fields.is_empty():
					local_fields = _terrain.call("get_native_local_moisture_fields")
			elif _terrain.has_method("get_land_cover_fields"):
				local_fields = _terrain.call("get_land_cover_fields")
			elif _terrain.has_method("get_local_moisture_fields"):
				local_fields = _terrain.call("get_local_moisture_fields")
			var local_moisture: PackedFloat32Array = local_fields.get("local_moisture", PackedFloat32Array())
			var final_wet: PackedInt32Array = local_fields.get("wet_tiles", PackedInt32Array())
			local_moisture_available = atmosphere_available and local_moisture.size() == tiles.size()
			var covers: PackedInt32Array = local_fields.get("land_cover", PackedInt32Array())
			var snow: PackedByteArray = local_fields.get("snow", PackedByteArray())
			land_cover_available = covers.size() == tiles.size() and snow.size() == tiles.size()
			for index in field.size():
				var sample := {}
				if tiles[index][0] != 3 and not final_wet.has(index):
					sample["temperature"] = field[index]
					if atmosphere_available:
						sample["moisture"] = humidity[index]
						sample["precipitation"] = rainfall[index]
					if local_moisture_available:
						sample["local_moisture"] = local_moisture[index]
					if land_cover_available:
						sample["land_cover"] = covers[index]
						sample["snow"] = snow[index]
				overlay.append(sample)
	var ready := not tiles.is_empty() and (not _climate or overlay.size() == tiles.size())
	# A live editor may still have the old climate count row after a reload.
	if is_instance_valid(_counts):
		_counts.visible = ready and not _climate
	_view.visible = ready
	_message.visible = not ready
	if _climate:
		# Editor script reloads preserve the existing panel without running _init again.
		if not is_instance_valid(_climate_controls) or not _climate_controls.is_initialized():
			if is_instance_valid(_climate_controls):
				remove_child(_climate_controls)
				_climate_controls.queue_free()
			_climate_controls = ClimateControls.new(EditorInterface.get_editor_undo_redo())
			add_child(_climate_controls)
			move_child(_climate_controls, 0)
		_climate_controls.sync(_terrain)
		if not is_instance_valid(_map_row):
			_create_climate_maps()
		if atmosphere_available and _scalar_views.size() < 3:
			_add_scalar_map("Precipitation · Low 0 → High 1", _preview.material_override)
		if local_moisture_available and _scalar_views.size() < 4:
			_add_scalar_map("Local moisture · Dry 0 → Wet 1", _preview.material_override)
		if land_cover_available and _scalar_views.size() < 5:
			_add_scalar_map("Snow potential", _preview.material_override)
		_map_row.visible = ready
		_view.get_parent().visible = not partial_climate or land_cover_available
		var moisture_column := _scalar_views[1].get_parent() as VBoxContainer
		moisture_column.visible = not partial_climate or atmosphere_available
		var moisture_title := moisture_column.get_child(0) as Label
		moisture_title.text = "Atmospheric moisture · Dry 0 → Wet 1" if atmosphere_available else "Moisture · Dry 0 → Wet 1"
		if _scalar_views.size() > 2:
			_scalar_views[2].get_parent().visible = atmosphere_available
		if _scalar_views.size() > 3:
			_scalar_views[3].get_parent().visible = local_moisture_available
		if _scalar_views.size() > 4:
			_scalar_views[4].get_parent().visible = land_cover_available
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
		palette = CLIMATE.COLORS

	var water_features: Dictionary
	var authored_ribbons: Array[PackedVector3Array] = []
	var show_native_rivers := true
	var has_authored_ribbons := false
	var water_categories := PackedInt32Array()
	var tile_centers := PackedVector3Array()
	var drainage := {}
	var drainage_count_index := -1
	var basin_count_index := -1
	var basin_tiles := PackedInt32Array()
	var selected_sources := PackedInt32Array()
	var wet_tiles := PackedInt32Array()
	var channels_available := false
	var basin_preview: Dictionary
	if _water:
		names = ["Shoreline edges"]
		palette = [SHORE_COLOR]
		water_features = _terrain.call("get_water_feature_preview")
		if _terrain.has_method("get_native_river_fields"):
			basin_preview = _terrain.call("get_native_river_fields")
			channels_available = not basin_preview.is_empty()
			if channels_available:
				wet_tiles = basin_preview.wet_tiles
			else:
				basin_preview = _terrain.call("get_native_basin_fields")
		elif _terrain.has_method("get_river_fields"):
			basin_preview = _terrain.call("get_river_fields")
			channels_available = not basin_preview.is_empty()
			if channels_available:
				wet_tiles = basin_preview.wet_tiles
		elif _terrain.has_method("get_basin_fields"):
			basin_preview = _terrain.call("get_basin_fields")
		if not basin_preview.is_empty():
			water_features = basin_preview.water_features
			drainage = basin_preview.drainage
		elif _terrain.has_method("get_drainage_fields"):
			var candidate: Dictionary = _terrain.call("get_drainage_fields")
			if candidate.downstream.size() == tiles.size():
				drainage = candidate
		has_authored_ribbons = _terrain.has_method("get_authored_river_ribbons")
		if has_authored_ribbons:
			authored_ribbons = _terrain.call("get_authored_river_ribbons")
			show_native_rivers = not _terrain.has_method("get_render_rivers") or _terrain.call("get_render_rivers")
		show_native_rivers = channels_available or (show_native_rivers and drainage.is_empty())
		if show_native_rivers:
			names.append("River segments")
			palette.append(RIVER_COLOR)
			if channels_available:
				for index in range(0, water_features.rivers.size(), 2):
					selected_sources.append(water_features.rivers[index])
		else:
			water_features["rivers"] = PackedInt32Array()
		if has_authored_ribbons:
			names.append("Authored rivers")
			palette.append(RIVER_COLOR)
		water_categories.resize(tiles.size())
		tile_centers.resize(tiles.size())
		for body: Dictionary in water_features.bodies:
			for tile_index: int in body.tiles:
				water_categories[tile_index] = 2 if body.ocean else 1
		for basin: Dictionary in water_features.get("basins", []):
			for tile_index: int in basin.tiles:
				water_categories[tile_index] = 3 if basin.marsh else 4 if not basin_preview.is_empty() else 1
				if not basin_preview.is_empty():
					basin_tiles.append(tile_index)
		if not drainage.is_empty():
			drainage_count_index = names.size()
			names.append_array(["Drainage links", "Sinks"])
			palette.append_array([DRAINAGE_COLOR, DRAINAGE_COLOR])
		if not basin_preview.is_empty():
			basin_count_index = names.size()
			names.append_array(["Generated lakes", "Marshes", "Overflow links"])
			palette.append_array([GENERATED_LAKE_COLOR, MARSH_COLOR, OVERFLOW_COLOR])
		var show_river_controls := drainage.is_empty() or channels_available
		_river_width_slider.get_parent().visible = show_river_controls
		_river_density_slider.get_parent().visible = show_river_controls
		_river_length_slider.get_parent().visible = show_river_controls
		if show_river_controls:
			_sync_river_controls()

	var counts := PackedInt32Array()
	counts.resize(names.size())
	var vertices := PackedVector3Array()
	var colors := PackedColorArray()
	var temperatures := PackedColorArray()
	var moistures := PackedColorArray()
	var precipitation := PackedColorArray()
	var local_moisture_colors := PackedColorArray()
	var snow_colors := PackedColorArray()
	var bounds := AABB()
	var has_bounds := false
	for tile_index in tiles.size():
		var tile: Array = tiles[tile_index]
		var category: int = tile[0]
		var points: PackedVector3Array = tile[1]
		var temperature_color := NO_CLIMATE_COLOR
		var moisture_color := NO_CLIMATE_COLOR
		var precipitation_color := NO_CLIMATE_COLOR
		var local_moisture_color := NO_CLIMATE_COLOR
		var snow_color := NO_CLIMATE_COLOR
		if _climate:
			var climate: Dictionary = overlay[tile_index]
			category = climate.get("land_cover", 0)
			if climate.has("snow"):
				snow_color = Color.WHITE if climate.snow else Color("#435845")
			if climate.has("temperature"):
				temperature_color = _climate_color(climate.temperature, TEMPERATURE_COLORS)
			if climate.has("moisture"):
				moisture_color = _climate_color(climate.moisture, MOISTURE_COLORS)
			if climate.has("precipitation"):
				precipitation_color = _climate_color(climate.precipitation, PRECIPITATION_COLORS)
			if climate.has("local_moisture"):
				local_moisture_color = _climate_color(climate.local_moisture, MOISTURE_COLORS)
		elif _water:
			category = water_categories[tile_index]
		if not _water and not _climate:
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
		var tile_color: Color
		if _water and category == 4:
			tile_color = GENERATED_LAKE_COLOR
		elif _water and category == 3 and basin_count_index >= 0:
			tile_color = MARSH_COLOR
		else:
			tile_color = WATER_COLORS[category] if _water else palette[category]
		if not drainage.is_empty() and category == 0:
			tile_color = _climate_color(drainage.normalized_runoff[tile_index], RUNOFF_COLORS)

		# Inset each tile slightly so adjacent tiles of the same biome remain distinct.
		for index in range(1, points.size() - 1):
			for point in [points[0], points[index], points[index + 1]]:
				vertices.append(center.lerp(point, 0.94))
				colors.append(tile_color)
				if _climate:
					temperatures.append(temperature_color)
					moistures.append(moisture_color)
					if atmosphere_available:
						precipitation.append(precipitation_color)
					if local_moisture_available:
						local_moisture_colors.append(local_moisture_color)
					if land_cover_available:
						snow_colors.append(snow_color)

	if _water:
		counts[0] = water_features.shorelines.size() >> 1
		if show_native_rivers:
			counts[1] = water_features.rivers.size() >> 1
		if has_authored_ribbons:
			counts[1 + int(show_native_rivers)] = authored_ribbons.size()
		if drainage_count_index >= 0:
			for index in drainage.downstream.size():
				if drainage.contributing_tiles[index] > 0 and not basin_tiles.has(index) and not selected_sources.has(index):
					counts[drainage_count_index + int(drainage.downstream[index] < 0)] += 1
		if basin_count_index >= 0:
			for basin: Dictionary in water_features.basins:
				counts[basin_count_index + int(basin.marsh)] += 1
				counts[basin_count_index + 2] += maxi(basin.overflow.size() - 1, 0)
	if not _climate:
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
			_draw_water_features(mesh, tiles, tile_centers, water_features, authored_ribbons, drainage, basin_tiles,
					selected_sources, wet_tiles)
		_preview.mesh = mesh
		if _climate:
			_set_scalar_mesh(_scalar_maps[0], arrays, temperatures)
			_set_scalar_mesh(_scalar_maps[1], arrays, moistures)
			if atmosphere_available:
				_set_scalar_mesh(_scalar_maps[2], arrays, precipitation)
			if local_moisture_available:
				_set_scalar_mesh(_scalar_maps[3], arrays, local_moisture_colors)
			if land_cover_available:
				_set_scalar_mesh(_scalar_maps[4], arrays, snow_colors)
		_frame_camera()


func _draw_water_features(mesh: ArrayMesh, tiles: Array, centers: PackedVector3Array,
		features: Dictionary, authored_ribbons: Array[PackedVector3Array], drainage: Dictionary,
		basin_tiles: PackedInt32Array, selected_sources: PackedInt32Array, wet_tiles: PackedInt32Array) -> void:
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
		var start := centers[upstream].lerp(crossing, 0.75) if wet_tiles.has(upstream) else centers[upstream]
		var end := centers[downstream].lerp(crossing, 0.75) if wet_tiles.has(downstream) else centers[downstream]
		if wet_tiles.has(upstream) and not wet_tiles.has(downstream):
			start = crossing
		if wet_tiles.has(downstream) and not wet_tiles.has(upstream):
			end = crossing
		for point in [start, crossing, crossing, end]:
			vertices.append(_lift(point, lift * 2.0, globe))
			colors.append(RIVER_COLOR)
	if not drainage.is_empty():
		for index in drainage.downstream.size():
			if drainage.contributing_tiles[index] == 0 or basin_tiles.has(index) or selected_sources.has(index):
				continue
			var center := centers[index]
			var points: PackedVector3Array = tiles[index][1]
			var diameter := center.distance_to(points[0]) * 2.0
			var destination: int = drainage.downstream[index]
			var arrow := PackedVector3Array()
			if destination < 0:
				var east := Vector3.RIGHT * diameter * 0.11
				var south := Vector3.BACK * diameter * 0.11
				arrow = PackedVector3Array([center - east, center - south, center - south, center + east,
						center + east, center + south, center + south, center - east])
			else:
				var direction := (centers[destination] - center).normalized()
				var tip := center + direction * diameter * 0.23
				var neck := tip - direction * diameter * 0.15
				var side := direction.cross(Vector3.UP) * diameter * 0.09
				arrow = PackedVector3Array([center - direction * diameter * 0.23, tip, neck - side, tip, neck + side, tip])
			for point in arrow:
				vertices.append(_lift(point, lift * 2.0, globe))
				colors.append(DRAINAGE_COLOR)
	for basin: Dictionary in features.get("basins", []):
		var path: PackedInt32Array = basin.overflow
		for index in range(1, path.size()):
			if selected_sources.has(path[index - 1]):
				continue
			var tail := centers[path[index - 1]]
			var tip := centers[path[index]]
			var direction := (tip - tail).normalized()
			var diameter := tail.distance_to(tip)
			var neck := tip - direction * diameter * 0.18
			var side := direction.cross(Vector3.UP) * diameter * 0.1
			for point: Vector3 in [tail, tip, neck - side, tip, neck + side, tip]:
				vertices.append(_lift(point, lift * 3.0, globe))
				colors.append(OVERFLOW_COLOR)

	if not vertices.is_empty():
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_COLOR] = colors
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_LINES, arrays)

	for ribbon in authored_ribbons:
		var footprint := PackedVector3Array()
		var ribbon_colors := PackedColorArray()
		for point in ribbon:
			point.y = 0.0
			footprint.append(_lift(point, lift * 2.0, globe))
			ribbon_colors.append(RIVER_COLOR)
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = footprint
		arrays[Mesh.ARRAY_COLOR] = ribbon_colors
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)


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


func _set_scalar_mesh(target: MeshInstance3D, arrays: Array, colors: PackedColorArray) -> void:
	arrays[Mesh.ARRAY_COLOR] = colors
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	target.mesh = mesh


func _climate_color(value: float, palette: Array) -> Color:
	var position := clampf(value, 0.0, 1.0) * 2.0
	var lower := mini(int(position), 1)
	var start: Color = palette[lower]
	return start.lerp(palette[lower + 1], position - lower)


func _update_counts(names: Array, palette: Array, counts: PackedInt32Array) -> void:
	while _count_labels.size() < names.size():
		var label := Label.new()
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

	for index in _scalar_cameras.size():
		var camera := _scalar_cameras[index]
		var size := _scalar_views[index].size
		var map_aspect := maxf(size.x, 1.0) / maxf(size.y, 1.0)
		camera.size = 2.15 * _radius / minf(map_aspect, 1.0)
		camera.near = _camera.near
		camera.far = _camera.far
		camera.transform = _camera.transform


func _orbit_preview(event: InputEvent) -> void:
	if not is_instance_valid(_terrain) or not _terrain.is_class("Polyhedron"):
		return
	if event is InputEventMouseMotion and event.button_mask & MOUSE_BUTTON_MASK_LEFT:
		_orbit.x -= event.relative.x * 0.01
		_orbit.y = clampf(_orbit.y + event.relative.y * 0.01, -1.5, 1.5)
		_frame_camera()
