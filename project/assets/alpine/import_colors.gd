@tool
extends EditorScenePostImport

# These meshes store the palette in glTF COLOR_0, in linear space.
func _post_import(scene: Node) -> Object:
	for part: MeshInstance3D in scene.find_children("*", "MeshInstance3D", true, false):
		for index in part.mesh.get_surface_count():
			var material := part.get_active_material(index) as BaseMaterial3D
			if material:
				material.vertex_color_use_as_albedo = true
				material.vertex_color_is_srgb = false
	return scene
