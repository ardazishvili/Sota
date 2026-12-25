@tool
extends VBoxContainer

const TerrainCase = preload("res://addons/sota/terrain_case.gd")
const ValidationMap = preload("res://addons/sota/validation_map.gd")
const ValidationView = preload("res://addons/sota/validation_view.gd")

var _status := Label.new()
var _list := ItemList.new()
var _details := Label.new()
var _map := ValidationMap.new()
var _view := ValidationView.new()
var _mode := OptionButton.new()
var _fit := Button.new()
var _steps := []
var _step := -1


func _init() -> void:
	var toolbar := HBoxContainer.new()
	add_child(toolbar)
	var open := Button.new()
	open.text = "Load grid case"
	toolbar.add_child(open)
	_mode.add_item("Map")
	_mode.add_item("3D")
	_mode.set_item_disabled(1, true)
	_mode.item_selected.connect(_update_preview)
	toolbar.add_child(_mode)
	_fit.text = "Fit grid"
	_fit.tooltip_text = "Drag to orbit. Scroll to zoom."
	_fit.pressed.connect(_view.fit_grid)
	_fit.hide()
	toolbar.add_child(_fit)
	toolbar.add_child(_status)
	var dialog := FileDialog.new()
	dialog.access = FileDialog.ACCESS_FILESYSTEM
	dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	dialog.show_hidden_files = true
	dialog.add_filter("*.json", "Terrain case")
	add_child(dialog)
	open.pressed.connect(func(): dialog.popup_centered_ratio(0.7))
	dialog.file_selected.connect(load_case)

	var split := HSplitContainer.new()
	split.size_flags_vertical = Control.SIZE_EXPAND_FILL
	split.custom_minimum_size = Vector2(0, 210)
	add_child(split)
	var sidebar := VBoxContainer.new()
	sidebar.custom_minimum_size = Vector2(340, 0)
	split.add_child(sidebar)
	_list.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_list.item_selected.connect(_select)
	sidebar.add_child(_list)
	_details.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	sidebar.add_child(_details)
	var preview := Control.new()
	preview.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	split.add_child(preview)
	preview.add_child(_map)
	_map.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_map.resized.connect(_map.queue_redraw)
	preview.add_child(_view)
	_view.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_view.hide()


func _valid_stage(value: Variant) -> bool:
	return (value is float or value is int) and value == int(value) \
		and value >= RidgeHexGrid.STAGE_BASE_TERRAIN and value <= RidgeHexGrid.STAGE_COMPLETE


func _is_grid_case(data: Variant) -> bool:
	if not data is Dictionary or data.get("schema_version") != 1:
		return false
	if not data.get("case_id") is String or not data.get("settings") is Dictionary:
		return false
	if not data.get("limits") is Dictionary or not data.get("edits") is Array:
		return false
	if not data.has_all(["authored_biomes", "authored_rivers", "maximum_stage"]):
		return false
	if not _valid_stage(data.maximum_stage):
		return false
	var settings: Dictionary = data.settings
	if settings.get("layout") not in ["hexagonal_grid", "rectangular_grid"]:
		return false
	if not settings.has_all(["grid_size", "grid_width", "grid_height", "divisions", "render_rivers",
			"biome_thresholds", "biome_elevation_range", "climate_enabled", "dune_height", "tundra_height",
			"dune_direction_degrees", "continuous_dunes"] + TerrainCase.CLIMATE_KEYS):
		return false
	for key in ["biome_thresholds", "biome_elevation_range", "temperature_cutoffs", "moisture_cutoffs"]:
		if not settings[key] is Array or settings[key].size() != (3 if key == "biome_thresholds" else 2):
			return false
	if data.authored_rivers != null and not data.authored_rivers is Array:
		return false
	for edit in data.edits:
		if not edit is Dictionary or not edit.get("settings") is Dictionary or not _valid_stage(edit.get("maximum_stage")):
			return false
	return true


func load_case(path: String) -> void:
	_list.clear()
	_steps.clear()
	_step = -1
	_view.clear()
	_mode.set_item_disabled(1, true)
	_mode.select(0)
	_update_preview(0)
	_details.text = ""
	_map.show_finding({}, {})
	var json := JSON.new()
	if json.parse(FileAccess.get_file_as_string(path)) != OK or not _is_grid_case(json.data):
		_status.text = "Choose a saved hexagonal or rectangular grid case."
		return
	var data: Dictionary = json.data
	_status.text = "Generating terrain…"
	_steps = _view.load_case(data)
	for step in _steps.size():
		for rule in _steps[step].get("rules", []):
			for finding in rule.findings:
				var label := "%d · %s · %s" % [step, rule.severity, rule.rule]
				var row := _list.add_item(label)
				_list.set_item_metadata(row, {"step": step, "rule": rule, "finding": finding})
	var count := _list.item_count
	var summary := "1 finding" if count == 1 else "%d findings" % count
	_status.text = "%s · %s · %s" % [data.case_id, _steps.back().get("status", "failed"), summary]
	if _list.item_count:
		_list.select(0)
		_select(0)
	else:
		_show_step(_steps.size() - 1, {})


func _select(row: int) -> void:
	var item: Dictionary = _list.get_item_metadata(row)
	var finding: Dictionary = item.finding
	_details.text = "%s · %s\n%s\nTiles %s · Segments %s\nMeasured %s · Threshold %s" % [
		item.rule["pass"], item.rule.rule, finding.explanation, finding.tiles, finding.segments,
		finding.get("measured", "—"), finding.get("threshold", "—")]
	_show_step(item.step, finding)


func _show_step(step: int, finding: Dictionary) -> void:
	_step = step
	var snapshot: Dictionary = _steps[step].snapshot
	_map.show_finding(snapshot, finding)
	var available: bool = _steps[step].get("status") == "completed" and snapshot.get("water_surface_geometry") != null \
		and not _map.polygons.is_empty()
	_mode.set_item_disabled(1, not available)
	_mode.set_item_tooltip(1, "Drag to orbit. Scroll to zoom." if available else "This step has no rendered grid.")
	if not available:
		_mode.select(0)
	_update_preview(_mode.selected)


func _update_preview(mode: int) -> void:
	_map.visible = mode == 0
	_view.visible = mode == 1
	_fit.visible = mode == 1
	if mode == 1:
		_view.show_step(_step, _map.finding)
