@tool
extends HexagonalRidgeHexGrid

signal authored_rivers_changed

@export var river_roots: Array[Path3D]

var river_paths: Array[Path3D]:
	get:
		var paths: Array[Path3D] = []
		for root in river_roots:
			if not is_instance_valid(root):
				continue
			paths.append(root)
			for child in root.find_children("*", "Path3D", true, false):
				if child.has_method("get_channel"):
					paths.append(child as Path3D)
		return paths
@export var center_mountains := false

const MOUNTAIN_CENTER := Vector2(5.0, 4.95)

var _moisture_refresh_pending := false


func _ready() -> void:
	for river in river_paths:
		river.connect("channel_updated", _on_channel_updated)
	if not center_mountains:
		return
	var biomes := PackedStringArray()
	for tile: Array in get_biome_preview_tiles():
		var corners: PackedVector3Array = tile[1]
		var center := (corners[0] + corners[3]) * 0.5
		var is_mountain := Vector2(center.x, center.z).distance_to(MOUNTAIN_CENTER) < get_diameter()
		biomes.append("M" if is_mountain else "P")
	set_biomes("".join(biomes), get_size())


func _on_channel_updated() -> void:
	authored_rivers_changed.emit()
	if not _moisture_refresh_pending:
		_moisture_refresh_pending = true
		_refresh_river_moisture.call_deferred()


func _refresh_river_moisture() -> void:
	_moisture_refresh_pending = false
	var paths: Array[PackedVector3Array] = []
	var widths: Array[PackedFloat32Array] = []
	for river in river_paths:
		if not is_instance_valid(river):
			continue
		var samples: Array = river.call("get_channel_samples")
		if samples.is_empty():
			continue
		var centerline: PackedVector3Array = samples[0]
		var channel_widths: PackedFloat32Array = samples[1]
		var relative_transform := global_transform.affine_inverse() * river.global_transform
		var points := PackedVector3Array()
		var local_widths := PackedFloat32Array()
		for i in centerline.size():
			points.append(relative_transform * centerline[i])
			var tangent := centerline[mini(i + 1, centerline.size() - 1)] - centerline[maxi(0, i - 1)]
			if tangent.cross(Vector3.UP).is_zero_approx() and i > 0:
				tangent = centerline[i] - centerline[i - 1]
			var across := tangent.cross(Vector3.UP).normalized() * channel_widths[i]
			var local_across := relative_transform.basis * across
			local_widths.append(Vector2(local_across.x, local_across.z).length())
		paths.append(points)
		widths.append(local_widths)
	set_river_moisture_paths(paths, widths)


func get_authored_river_ribbons() -> Array[PackedVector3Array]:
	var ribbons: Array[PackedVector3Array] = []
	for river in river_paths:
		if not is_instance_valid(river) or not river.is_visible_in_tree():
			continue
		var water := river.get_node_or_null("Water") as RiverMesh
		if not water or not water.is_visible_in_tree() or water.mesh == null or water.mesh.get_surface_count() == 0:
			continue
		var vertices: PackedVector3Array = water.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX]
		var ribbon := PackedVector3Array()
		if (water.mesh as ArrayMesh).surface_get_primitive_type(0) == Mesh.PRIMITIVE_TRIANGLE_STRIP:
			for i in range(vertices.size() - 2):
				for index in [i, i + 1 + i % 2, i + 2 - i % 2]:
					ribbon.append(to_local(water.to_global(vertices[index])))
		else:
			for vertex in vertices:
				ribbon.append(to_local(water.to_global(vertex)))
		ribbons.append(ribbon)
	return ribbons
