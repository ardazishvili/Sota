extends RefCounted


static func run(parent: Node) -> String:
	var grid_error := check_grid(parent)
	if not grid_error.is_empty():
		return grid_error
	var surface := MountainSurface.new()
	var noise := FastNoiseLite.new()
	var settings := {
		"diameter": 1.0, "height": 0.48, "width": 1.0, "shape": 0, "connection": 0,
		"crest_rounding": 0.2, "erosion": 0.5, "gully_density": 0.8, "gully_width": 2,
	}
	var ridge := {
		"summits": PackedVector2Array([Vector2.ZERO, Vector2.RIGHT]),
		"starts": PackedInt32Array([0]), "heights": PackedFloat32Array([1.0, 0.8]),
		"breadth": 1.0, "strength": 1.0,
	}
	var first := PackedVector3Array([Vector3.ZERO, Vector3.RIGHT, Vector3.BACK])
	var second := PackedVector3Array([Vector3.RIGHT, Vector3.RIGHT + Vector3.BACK, Vector3.BACK])
	var profile := surface.shape_profile(first, Vector3.ZERO, settings, noise)
	if profile.size() != first.size() or profile[0].y <= 0.0 or profile[1].x != first[1].x:
		return "Expected the mountain profile to raise the center and preserve horizontal coordinates"
	surface.generate([first, second], [ridge], settings, noise)
	var samples := surface.get_samples()
	if samples.size() != 4 or surface.get_cuts().size() != 4:
		return "Expected shared vertices to use the same mountain sample"
	if samples[0].z <= samples[2].z:
		return "Summit should be above the foot of the ridge"
	var meshes := surface.apply_heights(PackedFloat32Array([0.5, 0.4, 0.3, 0.2]))
	if meshes.size() != 2 or meshes[0][1] != meshes[1][0] or meshes[0][2] != meshes[1][2]:
		return "Height application opened a seam between triangles"
	if not is_equal_approx(meshes[0][1].y, 0.4) or first[1].y != 0.0:
		return "Height application used the wrong sample or changed its input"
	return check_placement()


static func check_placement() -> String:
	var sites := TerrainSites.new()
	var path := PackedVector2Array([Vector2.ZERO, Vector2.RIGHT])
	sites.setup(PackedVector3Array([Vector3(0, 0.1, 0)]), [path], Vector2.ZERO, 1.0)
	var samples := PackedVector4Array([Vector4(0, 0, 0.2, 0), Vector4(0.9, 0.9, 0.1, 0)])
	var graded := sites.grade(samples, 2.0)
	if not is_equal_approx(graded[0].z, 0.05) or graded[1] != samples[1]:
		return "Site grading did not respect the foundation or surrounding terrain"
	var scatter := TerrainScatter.new()
	var result := scatter.generate(graded, PackedFloat32Array([0, 0]), FastNoiseLite.new(),
			1.0, 2.0, {"origin": Vector2.ZERO, "extent": 1.0, "resolution": 32})
	var field: Image = result.field
	sites.paint(field)
	if field.get_pixel(20, 0).a < 0.9 or field.get_pixel(20, 31).a > 0.0:
		return "Road mask did not follow its authored path"
	for items in result.groups.values():
		if not items.is_empty():
			return "Terrain scatter placed an object in the water"
	var remote := Transform3D(Basis.IDENTITY, Vector3(1, 0, 1))
	var groups := sites.clear_sites({"PINE": [Transform3D.IDENTITY, remote], "LOG": [remote]})
	if groups.PINE != [remote] or not scatter.filter_obstacles(groups).LOG.is_empty():
		return "Terrain scatter did not respect the road or tree clearance"
	var channel := Curve3D.new()
	channel.add_point(Vector3.ZERO)
	channel.add_point(Vector3.RIGHT)
	var bridge := sites.bridge_transform(channel, Vector3(0.5, 0, 0), 0.06)
	if not bridge.origin.is_equal_approx(Vector3(0.5, 0.06, 0)) or not bridge.basis.z.is_equal_approx(Vector3.BACK):
		return "Bridge does not span the channel"
	return ""


static func check_grid(parent: Node) -> String:
	var grid := MountainChainGrid.new()
	grid.set_size(1)
	var layout := Resource.new()
	layout.set_meta("layout", {
		"tile_count": 7,
		"ranges": [{
			"connections": [{"tiles": PackedInt32Array([3, 4]), "starts": PackedInt32Array([0])}],
			"heights": [PackedFloat32Array([1.0, 0.8])],
			"offsets": PackedVector2Array([Vector2.ZERO, Vector2.ZERO]),
			"breadth": 1.0, "strength": 1.0,
		}],
	})
	layout.set_meta("cover", {"seed": 225, "resolution": 32})
	grid.layout = layout
	grid.terrain_material = ShaderMaterial.new()
	parent.add_child(grid)
	var meshes := grid.get_hex_meshes()
	var before: float = meshes[3].get_aabb().size.y
	grid.height = 0.7
	var after: float = meshes[3].get_aabb().size.y
	grid.free()
	if before <= 0.0 or after <= before:
		return "Native mountain grid did not apply the layout and update its height"
	return ""
