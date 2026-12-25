@tool
extends EditorPlugin

const TerrainPreview = preload("res://addons/sota/terrain_preview.gd")
const ValidationPanel = preload("res://addons/sota/validation_panel.gd")

var _biome_preview: TerrainPreview
var _climate_preview: TerrainPreview
var _water_preview: TerrainPreview
var _validation: ValidationPanel


func _enter_tree() -> void:
	_biome_preview = TerrainPreview.new()
	_climate_preview = TerrainPreview.new(TerrainPreview.Mode.CLIMATE)
	_water_preview = TerrainPreview.new(TerrainPreview.Mode.WATER)
	add_control_to_bottom_panel(_biome_preview, "Biome Preview")
	add_control_to_bottom_panel(_climate_preview, "Climate Preview")
	add_control_to_bottom_panel(_water_preview, "Water Preview")
	_validation = ValidationPanel.new()
	add_control_to_bottom_panel(_validation, "Validation")
	get_editor_interface().get_selection().selection_changed.connect(_selection_changed)
	scene_changed.connect(_scene_changed)
	_selection_changed()


func _exit_tree() -> void:
	remove_control_from_bottom_panel(_validation)
	_validation.queue_free()
	scene_changed.disconnect(_scene_changed)
	get_editor_interface().get_selection().selection_changed.disconnect(_selection_changed)
	for preview in [_biome_preview, _climate_preview, _water_preview]:
		preview.set_terrain(null)
		remove_control_from_bottom_panel(preview)
		preview.queue_free()


func _scene_changed(root: Node) -> void:
	_select_scene_settings.call_deferred(root)


func _select_scene_settings(root: Node) -> void:
	var editor := get_editor_interface()
	if is_instance_valid(root) and root == editor.get_edited_scene_root() \
			and root.has_method("get_base_terrain_grids"):
		var selection := editor.get_selection()
		if selection.get_selected_nodes().is_empty():
			selection.add_node(root)
			editor.edit_node(root)
	_selection_changed()


func _is_terrain(candidate: Node) -> bool:
	return candidate is Node3D and candidate.has_method("get_biome_preview_tiles") and candidate.has_signal("biome_preview_changed")


func _unique_terrain(root: Node) -> Node3D:
	if _is_terrain(root):
		return root as Node3D
	var terrain: Node3D
	for candidate in root.find_children("*", "Node3D", true, true):
		if _is_terrain(candidate):
			if terrain:
				return null
			terrain = candidate as Node3D
	return terrain


func _terrain_for_selection(selected: Node, root: Node) -> Node3D:
	var candidate := selected
	while candidate:
		if _is_terrain(candidate):
			return candidate as Node3D
		if candidate.has_method("get_preview_terrain"):
			var referenced: Node = candidate.call("get_preview_terrain")
			if is_instance_valid(referenced) and _is_terrain(referenced):
				return referenced as Node3D
		if candidate == root:
			break
		candidate = candidate.get_parent()
	return _unique_terrain(selected)


func _selection_changed() -> void:
	var editor := get_editor_interface()
	var selected := editor.get_selection().get_selected_nodes()
	var root := editor.get_edited_scene_root()
	var terrain: Node3D
	if selected.size() == 1:
		terrain = _terrain_for_selection(selected[0], root)
	if not terrain and root and selected.size() <= 1:
		terrain = _unique_terrain(root)

	_biome_preview.set_terrain(terrain)
	_climate_preview.set_terrain(terrain)
	_water_preview.set_terrain(terrain)
