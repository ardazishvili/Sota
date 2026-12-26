# Run with Godot --path project --resolution 1200x800 --script ../tests/caribbean_views.gd
# Use a rendering display. Compare .cache/caribbean-current-*.png with the frozen F2 views.
extends SceneTree


func _initialize() -> void:
	call_deferred("_capture")


func _capture() -> void:
	if DisplayServer.get_name() == "headless":
		push_error("Caribbean captures require a rendering display.")
		quit(1)
		return
	var output := ProjectSettings.globalize_path("res://../.cache")
	if DirAccess.make_dir_recursive_absolute(output) != OK:
		push_error("Cannot create " + output)
		quit(1)
		return
	var scene := preload("res://demo_terrain/caribbean/caribbean.tscn").instantiate()
	root.add_child(scene)
	# Freeze the surf and skiff before waiting for the asynchronous ground texture.
	scene.set_process(false)
	var noise := preload("res://demo_terrain/caribbean/ground_noise.tres")
	if noise.get_image() == null:
		await noise.changed

	var camera: Camera3D = scene.get_node("Camera3D")
	for view in ["oblique", "overhead", "detail"]:
		if view == "overhead":
			camera.position = Vector3(0, 12, 0)
			camera.rotation_degrees = Vector3(-90, 0, 0)
			camera.size = 10.8
		elif view == "detail":
			camera.position = Vector3(3.2, 3.8, 9)
			camera.look_at(Vector3(1.95, 0.22, 1.0))
			camera.size = 2.85
		for frame in 3:
			await RenderingServer.frame_post_draw
		var path := output.path_join("caribbean-current-%s.png" % view)
		if root.get_texture().get_image().save_png(path) != OK:
			push_error("Cannot save " + path)
			quit(1)
			return
		print("Saved ", path)
	quit()
