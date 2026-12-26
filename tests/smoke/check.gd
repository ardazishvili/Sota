extends Node

const RIVER_CHECK = preload("res://rivers.gd")
const MOUNTAIN_CHECK = preload("res://mountain_surface.gd")
const GENERATION_STAGES_CHECK = preload("res://generation_stages.gd")
const HONEYCOMB_SCENE = "res://honeycomb.tscn"
const EXPECTED_CELL_COUNT = 6


func _ready() -> void:
	for class_name_to_check in [&"RectHexGrid", &"RectHoneycomb", &"HexagonalHoneycomb"]:
		if not ClassDB.class_exists(class_name_to_check):
			fail("ClassDB registration: %s is missing" % class_name_to_check)
			return

		var instance = ClassDB.instantiate(class_name_to_check)
		if instance == null:
			fail("ClassDB instantiation: %s could not be instantiated" % class_name_to_check)
			return
		instance.free()

	var packed_scene = load(HONEYCOMB_SCENE) as PackedScene
	if packed_scene == null:
		fail("Scene load: could not load %s" % HONEYCOMB_SCENE)
		return

	var honeycomb = packed_scene.instantiate()
	if honeycomb == null:
		fail("Scene instantiation: could not instantiate %s" % HONEYCOMB_SCENE)
		return
	if not honeycomb.is_class("RectHoneycomb"):
		honeycomb.free()
		fail("Scene instantiation: expected RectHoneycomb as the root")
		return

	var cell_count: int = honeycomb.get_cells().size()
	honeycomb.free()
	if cell_count != EXPECTED_CELL_COUNT:
		fail("Honeycomb cell count: expected %d, got %d" % [EXPECTED_CELL_COUNT, cell_count])
		return

	for level in ["phases", "verbose"]:
		var scene_path = "res://terrain_%s.tscn" % level
		print("Sota terrain smoke begin: ", level)
		var terrain_scene = load(scene_path) as PackedScene
		if terrain_scene == null:
			fail("Scene load: could not load %s" % scene_path)
			return
		var terrain = terrain_scene.instantiate()
		if terrain == null:
			fail("Scene instantiation: could not instantiate %s" % scene_path)
			return
		terrain.free()
		print("Sota terrain smoke end: ", level)

	var mountain_error := MOUNTAIN_CHECK.run(self)
	if not mountain_error.is_empty():
		fail(mountain_error)
		return
	var river_error := RIVER_CHECK.run(self)
	if not river_error.is_empty():
		fail(river_error)
		return
	var generation_error := GENERATION_STAGES_CHECK.run(self)
	if not generation_error.is_empty():
		fail(generation_error)
		return

	print("Sota runtime check passed")
	get_tree().quit()


func fail(message: String) -> void:
	push_error("Sota smoke check failed: " + message)
	get_tree().quit(1)
