@tool
extends "res://demo_terrain/generation_land_cover.gd"

@export_range(0.0, 0.3, 0.01) var dune_height := 0.25:
	set(value):
		dune_height = value
		if is_node_ready():
			_update_relief()
@export_range(0.0, 0.3, 0.01) var tundra_height := 0.20:
	set(value):
		tundra_height = value
		if is_node_ready():
			_update_relief()
@export_range(0.0, 360.0, 1.0) var dune_direction_degrees := 35.0:
	set(value):
		dune_direction_degrees = value
		if is_node_ready():
			_update_relief()


func _ready() -> void:
	super._ready()
	_update_relief()


func _update_relief() -> void:
	set_climate_relief(dune_height, tundra_height, dune_direction_degrees)


func get_climate_relief_fields() -> Dictionary:
	return get_native_relief_fields()
