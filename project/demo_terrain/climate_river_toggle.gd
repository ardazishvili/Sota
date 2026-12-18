extends CheckButton

@export var terrain_grids: Array[HexagonalRidgeHexGrid]
@export var river_roots: Array[River]


func _ready() -> void:
	toggled.connect(_set_hex_edge_rivers)


func _set_hex_edge_rivers(enabled: bool) -> void:
	for terrain in terrain_grids:
		terrain.hex_edge_rivers = enabled
	for river in river_roots:
		river.follow_hex_edges = enabled
		for tributary in river.find_children("*", "River", true, false):
			tributary.follow_hex_edges = enabled
