@tool
extends EditorPlugin

const TerrainPreview = preload("res://addons/sota/terrain_preview.gd")

var _biome_preview: TerrainPreview
var _climate_preview: TerrainPreview
var _water_preview: TerrainPreview


func _enter_tree() -> void:
	_biome_preview = TerrainPreview.new()
	_climate_preview = TerrainPreview.new(TerrainPreview.Mode.CLIMATE)
	_water_preview = TerrainPreview.new(TerrainPreview.Mode.WATER)
	add_control_to_bottom_panel(_biome_preview, "Biome Preview")
	add_control_to_bottom_panel(_climate_preview, "Climate Preview")
	add_control_to_bottom_panel(_water_preview, "Water Preview")
	get_editor_interface().get_selection().selection_changed.connect(_selection_changed)
	_selection_changed()


func _exit_tree() -> void:
	get_editor_interface().get_selection().selection_changed.disconnect(_selection_changed)
	for preview in [_biome_preview, _climate_preview, _water_preview]:
		preview.set_terrain(null)
		remove_control_from_bottom_panel(preview)
		preview.queue_free()


func _selection_changed() -> void:
	var selected := get_editor_interface().get_selection().get_selected_nodes()
	var terrain: Node3D
	if selected.size() == 1 and selected[0] is Node3D:
		var candidate := selected[0] as Node3D
		if candidate.has_method("get_biome_preview_tiles") and candidate.has_signal("biome_preview_changed"):
			terrain = candidate

	_biome_preview.set_terrain(terrain)
	_climate_preview.set_terrain(terrain)
	_water_preview.set_terrain(terrain)
