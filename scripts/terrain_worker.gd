extends SceneTree

const TerrainCase = preload("res://addons/sota/terrain_case.gd")


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var args := OS.get_cmdline_user_args()
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[0]))
	var report := TerrainCase.new(root, true).run(data, "--compare" in args)
	var output := FileAccess.open(args[1], FileAccess.WRITE)
	output.store_string(JSON.stringify(report, "", true, true))
	output.close()
	quit()
