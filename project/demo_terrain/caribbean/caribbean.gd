@tool
extends Node3D

# North to south, in HexagonalRidgeHexGrid traversal order.
# P = land, W = ocean.
const Models := preload("res://assets/caribbean/models.gd")
const Vegetation := preload("vegetation.gd")
const RINGS := 6
const PALM_GROUP_RADIUS := 0.36
const ROWS := [
	"PPPPPPP",
	"PPPPPPPP",
	"PPPPPPPPP",
	"PPPPPPPPPP",
	"PPPPPPPPPPP",
	"PPPPPPPPPPPP",
	"PPPPPPPPPPPPP",
	"PPPPPWWWPPPP",
	"PPPPWWWWWPW",
	"PPWWWWWWWW",
	"WWWWWWWWW",
	"WWWWWWWW",
	"WWWWWWW",
]

@export_range(0.0, 0.035, 0.005) var displacement := 0.03:
	set(value):
		displacement = value
		if is_node_ready():
			_preview()

enum Profile { SAND, ROCK, MIXED }

@export var profile := Profile.MIXED:
	set(value):
		profile = value
		if is_node_ready():
			_preview()

## Reference elevation for the varying authored cliff crest.
@export_range(0.55, 1.0, 0.01) var cliff_height := 0.70:
	set(value):
		cliff_height = value
		if is_node_ready():
			_preview()

enum Layout { AUTHORED, PROCEDURAL }

## Authored preserves the two Caribbean playas and their limestone headland.
@export var layout := Layout.AUTHORED:
	set(value):
		layout = value
		notify_property_list_changed()
		if is_node_ready():
			_preview()

@export_group("Procedural shoreline")
@export_range(1, 16, 1, "or_greater", "suffix:tiles") var minimum_playa_length := 2:
	set(value):
		minimum_playa_length = maxi(1, value)
		if minimum_playa_length > maximum_playa_length:
			maximum_playa_length = minimum_playa_length
		else:
			_refresh_segments()

@export_range(1, 16, 1, "or_greater", "suffix:tiles") var maximum_playa_length := 8:
	set(value):
		maximum_playa_length = maxi(1, value)
		if maximum_playa_length < minimum_playa_length:
			minimum_playa_length = maximum_playa_length
		else:
			_refresh_segments()

@export_range(1, 16, 1, "or_greater", "suffix:tiles") var minimum_cliff_length := 1:
	set(value):
		minimum_cliff_length = maxi(1, value)
		if minimum_cliff_length > maximum_cliff_length:
			maximum_cliff_length = minimum_cliff_length
		else:
			_refresh_segments()

@export_range(1, 16, 1, "or_greater", "suffix:tiles") var maximum_cliff_length := 3:
	set(value):
		maximum_cliff_length = maxi(1, value)
		if maximum_cliff_length < minimum_cliff_length:
			minimum_cliff_length = maximum_cliff_length
		else:
			_refresh_segments()

@export_range(0.01, 2.0, 0.01, "or_greater", "suffix:tiles") var minimum_playa_width := 0.3:
	set(value):
		minimum_playa_width = maxf(0.01, value)
		if minimum_playa_width > maximum_playa_width:
			maximum_playa_width = minimum_playa_width
		else:
			_refresh_segments()

@export_range(0.01, 2.0, 0.01, "or_greater", "suffix:tiles") var maximum_playa_width := 1.0:
	set(value):
		maximum_playa_width = maxf(0.01, value)
		if maximum_playa_width < minimum_playa_width:
			minimum_playa_width = maximum_playa_width
		else:
			_refresh_segments()

@export_range(0.01, 2.0, 0.01, "or_greater") var minimum_cliff_height := 0.4:
	set(value):
		minimum_cliff_height = maxf(0.01, value)
		if minimum_cliff_height > maximum_cliff_height:
			maximum_cliff_height = minimum_cliff_height
		else:
			_refresh_segments()

@export_range(0.01, 2.0, 0.01, "or_greater") var maximum_cliff_height := 0.9:
	set(value):
		maximum_cliff_height = maxf(0.01, value)
		if maximum_cliff_height < minimum_cliff_height:
			minimum_cliff_height = maximum_cliff_height
		else:
			_refresh_segments()

## Total length of each blend in tile diameters.
@export_range(0.0, 2.0, 0.01) var transition_length := 0.3:
	set(value):
		transition_length = value
		_refresh_segments()

@export var shoreline_seed := 202:
	set(value):
		shoreline_seed = value
		_refresh_segments()

@export_group("Tropical water")
## Use the procedural shoreline seed or the authored reference seed (202).
@export var use_shoreline_seed := true:
	set(value):
		use_shoreline_seed = value
		notify_property_list_changed()
		if is_node_ready():
			_update_ocean()

@export var water_seed := 202:
	set(value):
		water_seed = value
		if is_node_ready() and not use_shoreline_seed:
			_update_ocean()

@export var seabed := true:
	set(value):
		seabed = value
		if is_node_ready():
			_update_water()

## Waves, broken foam and caustics. The editor displays a still frame.
@export var water_effects := true:
	set(value):
		water_effects = value
		if is_node_ready():
			_update_water()

@export_range(0.0, 0.12, 0.005) var wave_height := 0.065:
	set(value):
		wave_height = value
		if is_node_ready():
			_update_water()

@export_range(0.85, 3.0, 0.05) var wavelength := 1.45:
	set(value):
		wavelength = value
		if is_node_ready():
			_update_water()

@export_range(0.0, 2.0, 0.05) var wave_speed := 0.55:
	set(value):
		wave_speed = value
		if is_node_ready():
			_update_water()

## Zero points inland along the negative Z axis. Positive angles turn east.
@export_range(-180.0, 180.0, 1.0, "degrees") var wave_direction := -12.0:
	set(value):
		wave_direction = value
		if is_node_ready():
			_update_water()

@export_range(0.0, 1.5, 0.05) var foam_intensity := 0.8:
	set(value):
		foam_intensity = value
		if is_node_ready():
			_update_water()

@export_group("Vegetation")
@export var palms_enabled := true:
	set(value):
		palms_enabled = value
		if is_node_ready():
			_palms.visible = value

@export_range(0.15, 1.0, 0.01) var palm_scale := 0.55:
	set(value):
		value = clampf(value, 0.15, 1.0)
		if is_node_ready():
			for tree: MeshInstance3D in _palms.get_children():
				tree.scale *= value / palm_scale
		palm_scale = value


@export var vegetation_enabled := true:
	set(value):
		vegetation_enabled = value
		if is_node_ready():
			_vegetation.visible = value


var _surface := CoastalSurface.new()
var _vegetation := Vegetation.new()
var _palms := Node3D.new()
var _palm_meshes: Array[ArrayMesh] = []
var _ocean_material: ShaderMaterial
var _seafloor := MeshInstance3D.new()
var _spray := MeshInstance3D.new()
var _spray_material := ShaderMaterial.new()
var _boat := MeshInstance3D.new()
var _beached := MeshInstance3D.new()
var _boat_material := ShaderMaterial.new()
var _water_time := 0.0


func _update_water() -> void:
	_seafloor.visible = seabed
	_ocean_material.set_shader_parameter("seabed", seabed)
	var angle := deg_to_rad(wave_direction)
	for material: ShaderMaterial in [_ocean_material, banks.material_override, _spray_material, _boat_material]:
		material.set_shader_parameter("wave_direction", Vector2(sin(angle), -cos(angle)))
		material.set_shader_parameter("effects", water_effects)
		material.set_shader_parameter("wave_height", wave_height)
		material.set_shader_parameter("wavelength", wavelength)
		material.set_shader_parameter("wave_speed", wave_speed)
		material.set_shader_parameter("foam_intensity", foam_intensity)
	_spray.visible = water_effects and wave_height > 0.0 and foam_intensity > 0.0
	set_process(water_effects and wave_speed > 0.0 and not Engine.is_editor_hint())


func _process(delta: float) -> void:
	_water_time += delta
	_boat_material.set_shader_parameter("wave_time", _water_time)
	_spray_material.set_shader_parameter("wave_time", _water_time)
	_ocean_material.set_shader_parameter("wave_time", _water_time)
	banks.material_override.set_shader_parameter("wave_time", _water_time)


# Every disconnected coastline has its own distance origin and wet side.
class Coast:
	var curve := Curve2D.new()
	var segments := CoastalSegments.new()
	var samples := PackedVector2Array()
	var sections := PackedVector3Array()
	var water_side: Vector2
	var closed: bool


var targets := {}
var rows := ROWS.duplicate()
var coasts: Array[Coast] = []
var _water_centers := PackedVector2Array()
var _diameter: float
var _bank_tops := PackedVector3Array()
var _land := {}
var _water := PackedVector3Array()
var _water_displacement := -1.0
var _active_water_seed := 202
var _water_arrays := []
var _water_sources := PackedInt32Array()
var _nearshore := {}
var outlines: Array[PackedVector2Array]

@onready var terrain: HexagonalRidgeHexGrid = $Terrain
@onready var banks: MeshInstance3D = $Banks


func _ready() -> void:
	terrain.set_biomes("".join(rows), RINGS)
	_vegetation.name = "Vegetation"
	terrain.add_child(_vegetation, false, Node.INTERNAL_MODE_BACK)
	_vegetation.visible = vegetation_enabled
	_palms.name = "Palms"
	terrain.add_child(_palms, false, Node.INTERNAL_MODE_BACK)
	_palms.visible = palms_enabled
	for palm in Models.PALMS:
		_palm_meshes.append(Models.mesh(palm))
	var features := terrain.get_water_feature_preview()
	outlines.assign(terrain.get_shoreline_paths())
	var geometry := terrain.get_render_geometry()
	var meshes := terrain.get_hex_meshes()
	var ground := banks.material_override as ShaderMaterial
	ground.set_shader_parameter("ground_noise", preload("ground_noise.tres"))
	for mesh: SotaMesh in meshes:
		mesh.material = ground
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	_ocean_material = preload("res://demo_terrain/caribbean/ocean.tres").duplicate()
	_ocean_material.set_shader_parameter("to_sun", $Sun.global_basis.z.normalized())
	ocean.material_override = _ocean_material
	var bottom := ShaderMaterial.new()
	bottom.shader = preload("seafloor.gdshader")
	_seafloor.material_override = bottom
	_seafloor.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	ocean.add_child(_seafloor, false, Node.INTERNAL_MODE_BACK)
	_spray_material.shader = preload("cliff_spray.gdshader")
	_spray.material_override = _spray_material
	_spray.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_spray.extra_cull_margin = 1.0
	banks.add_child(_spray, false, Node.INTERNAL_MODE_BACK)
	_water = SotaShoreline.water_fan(geometry.water_vertices, terrain.get_divisions())
	_build_boats()
	_update_water()
	_diameter = terrain.get_diameter()
	var tops := {}
	for triangles: PackedVector3Array in geometry.shore_banks_by_id.values():
		for vertex in triangles:
			if vertex.y > _water[0].y:
				tops[SotaShoreline.key(vertex)] = vertex
	_bank_tops = PackedVector3Array(tops.values())
	var land_meshes := {}
	for i in meshes.size():
		if features.bodies[0].tiles.has(i):
			var center: Vector3 = meshes[i].get_aabb().get_center()
			_water_centers.append(Vector2(center.x, center.z))
		else:
			land_meshes[meshes[i]] = true
	for tile: MeshInstance3D in terrain.find_children("*", "MeshInstance3D", true, false):
		if land_meshes.has(tile.mesh):
			_land[tile] = tile.mesh
	_preview()


func _build_boats() -> void:
	var heading := 0.53
	var bow := Vector2(cos(heading), -sin(heading))
	_boat.name = "FishingBoat"
	_boat.mesh = Models.mesh(Models.SKIFF)
	_boat.rotation.y = heading
	_boat.scale = Vector3.ONE / terrain.scale
	_boat.extra_cull_margin = 0.2
	_boat_material.shader = preload("skiff.gdshader")
	_boat.material_override = _boat_material
	terrain.add_child(_boat, false, Node.INTERNAL_MODE_BACK)
	for material: ShaderMaterial in [_boat_material, _ocean_material]:
		material.set_shader_parameter("bow", bow)
	_boat_material.set_shader_parameter("vertical_scale", terrain.scale.y)

	_beached.name = "BeachedBoat"
	_beached.mesh = Models.mesh(Models.BEACHED_SKIFF)
	var paint := ShaderMaterial.new()
	paint.shader = _boat_material.shader
	paint.set_shader_parameter("effects", false)
	_beached.material_override = paint
	terrain.add_child(_beached, false, Node.INTERNAL_MODE_BACK)


func _moor_boat() -> void:
	var mooring := Vector2(8.31, 7.26)
	if layout == Layout.PROCEDURAL:
		var coast := coasts[0]
		var section := func(point: Vector2) -> Vector3: return _section(coast, point)
		mooring = CoastalPlacement.new().moor_boat(
			mooring, coast.curve, coast.segments.runs, _diameter, RINGS, _water_arrays, _water_sources, section)
	_boat.position = Vector3(mooring.x, _water[0].y, mooring.y)
	for material: ShaderMaterial in [_boat_material, _ocean_material]:
		material.set_shader_parameter("mooring", mooring)


func _beach_boat(surfaces: Dictionary) -> void:
	var coast := coasts[0]
	var mooring := Vector2(_boat.position.x, _boat.position.z)
	var section := func(point: Vector2) -> Vector3: return _section(coast, point)
	var result := CoastalPlacement.new().beach_boat(
		surfaces, coast.curve, coast.water_side, mooring, _water[0].y, terrain.scale, section)
	_beached.visible = not result.is_empty()
	_ocean_material.set_shader_parameter("has_landing", _beached.visible)
	if _beached.visible:
		_beached.transform = result.transform
		_ocean_material.set_shader_parameter("landing", result.landing)


func _preview() -> void:
	# The preview is authored for the six-ring, six-division Caribbean grid.
	# Editing the native grid directly can replace its internal mesh nodes.
	if terrain.get_divisions() != 6 or _land.is_empty() or not is_instance_valid(_land.keys()[0]):
		push_warning("Reload the Caribbean scene after changing the native grid layout.")
		return
	targets = {}
	var slopes := PackedVector3Array()
	var level := _water[0].y
	coasts.clear()
	for path in outlines:
		var coast := Coast.new()
		coast.closed = path[0] == path[-1]
		var points := SotaShoreline.sample_coast(path, terrain.get_divisions(), displacement, targets)
		for point in points:
			coast.curve.add_point(point)
		var midpoint := (path[0] + path[1]) * 0.5
		var nearest := INF
		for center in _water_centers:
			var distance := midpoint.distance_squared_to(center)
			if distance < nearest:
				nearest = distance
				coast.water_side = center
		_prepare_segments(coast)
		coasts.append(coast)
		slopes.append_array(SotaShoreline.slope(points, level, coast.water_side))
	var land_seed := shoreline_seed if layout == Layout.PROCEDURAL else 202
	# Shift every ground layer together, independent of the water controls.
	var offset := Vector2.ZERO
	if land_seed != 202:
		var rng := RandomNumberGenerator.new()
		rng.seed = land_seed
		offset = Vector2(rng.randf(), rng.randf()) * 32.0
	banks.material_override.set_shader_parameter("ground_offset", offset)
	var tiles := _land.keys()
	var originals := []
	for tile in tiles:
		originals.append(_land[tile].get_vertices())
	var heights := Vector2.ZERO
	if layout == Layout.PROCEDURAL:
		heights = Vector2(minimum_cliff_height, maximum_cliff_height)
	var meshes := _surface.land(originals, targets, _land_profile, level, land_seed, _diameter, heights)
	var surfaces := {}
	for i in tiles.size():
		var tile: MeshInstance3D = tiles[i]
		var arrays: Array = meshes[i]
		surfaces[tile] = arrays
		var preview := ArrayMesh.new()
		preview.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		preview.surface_set_material(0, banks.material_override)
		tile.mesh = preview
	banks.mesh = _surface.bank(slopes, _shore_profile)
	_update_ocean()
	_moor_boat()
	_beach_boat(surfaces)
	_update_spray(level)
	_place_palms(surfaces, land_seed)
	_vegetation.populate(surfaces, land_seed, level, _palms, _sheltered)


func _sheltered(point: Vector2) -> bool:
	var coast := _nearest_coast(point)
	return _exposure(coast.curve.get_closest_offset(point) / _diameter, coast) < -0.22


func _shore_profile(point: Vector2) -> Vector3:
	return _section(_nearest_coast(point), point)


func _land_profile(point: Vector2) -> Vector4:
	var coast := _nearest_coast(point)
	var distance := point.distance_to(coast.curve.get_closest_point(point))
	var section := _section(coast, point, distance)
	return Vector4(section.x, section.y, section.z, distance)


func _curves() -> Array[Curve2D]:
	var curves: Array[Curve2D] = []
	for coast in coasts:
		curves.append(coast.curve)
	return curves


func _cache_water_outline() -> void:
	_water_displacement = displacement
	var fan := SotaShoreline.deform(_water, targets)
	var vertices := SotaShoreline.water_rings(fan, terrain.get_divisions())
	var outline := _surface.water(vertices, _curves())
	_water_arrays = outline.arrays
	_water_sources = outline.sources
	_nearshore = outline.nearshore


func _rebuild_seafloor(selected: int) -> void:
	_active_water_seed = selected
	var phase := Vector3.ZERO
	var shift := Vector2.ZERO
	var width := 1.0
	var ridge_shift := 0.0
	if selected != 202:
		var rng := RandomNumberGenerator.new()
		rng.seed = selected
		phase = Vector3(rng.randf(), rng.randf(), rng.randf()) * TAU
		shift = Vector2(rng.randf_range(-0.74, 0.74), rng.randf_range(-0.59, 0.59))
		width = rng.randf_range(0.75, 1.27)
		ridge_shift = rng.randf_range(-0.43, 0.43)
	for material: ShaderMaterial in [_ocean_material, banks.material_override, _spray_material, _boat_material]:
		material.set_shader_parameter("wave_phase", phase)
	_seafloor.material_override.set_shader_parameter("pattern_offset", Vector2(phase.x, phase.y))
	var floor_arrays := _surface.seabed(_water_arrays, _water_sources, selected, phase, shift, width, ridge_shift)
	_water_arrays[Mesh.ARRAY_TEX_UV2] = floor_arrays[Mesh.ARRAY_TEX_UV2]
	_water_arrays[Mesh.ARRAY_COLOR] = floor_arrays[Mesh.ARRAY_COLOR]
	var bottom := ArrayMesh.new()
	bottom.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, floor_arrays)
	_seafloor.mesh = bottom


func _update_ocean() -> void:
	var ocean := terrain.get_node("WaterSurface") as MeshInstance3D
	var selected := water_seed
	if use_shoreline_seed:
		selected = shoreline_seed if layout == Layout.PROCEDURAL else 202
	var moved := _water_displacement != displacement
	if moved:
		_cache_water_outline()
		ocean.extra_cull_margin = 0.2
	var rebuild := moved or _active_water_seed != selected
	if rebuild:
		_rebuild_seafloor(selected)
	var profiles_with_rock: PackedVector2Array = _water_arrays[Mesh.ARRAY_TEX_UV2].duplicate()
	for shore: Vector2 in _nearshore:
		var weight := _section(_nearest_coast(shore), shore).y
		for i in _nearshore[shore]:
			profiles_with_rock[i].x = weight
	if rebuild or profiles_with_rock != _water_arrays[Mesh.ARRAY_TEX_UV2]:
		_water_arrays[Mesh.ARRAY_TEX_UV2] = profiles_with_rock
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _water_arrays)
		ocean.mesh = mesh


func _update_spray(level: float) -> void:
	var sides := PackedVector2Array()
	for coast in coasts:
		sides.append(coast.water_side)
	_spray.mesh = _surface.spray(_curves(), sides, level, _shore_profile)


# Authored widths in terrain space. The eastern spur separates the two beaches.
static func beach_width(x: float) -> float:
	var main := smoothstep(1.3, 4.7, x) * (1.0 - smoothstep(5.85, 7.12, x))
	var east := smoothstep(7.5, 8.25, x) * (1.0 - smoothstep(9.3, 10.1, x))
	return 0.045 + 0.83 * main + 0.48 * east


func rock_weight(point: Vector2) -> float:
	match profile:
		Profile.ROCK:
			return 1.0
		Profile.SAND:
			return 0.0
	# Follow the bend of the eastern spur, tapering into both beaches.
	var axis := 7.24 + 0.32 * (point.y - 5.5)
	return 1.0 - smoothstep(0.32, 0.93, absf(point.x - axis))


func _validate_property(property: Dictionary) -> void:
	if property.name == "water_seed" and use_shoreline_seed:
		property.usage &= ~PROPERTY_USAGE_EDITOR
	var authored := layout == Layout.AUTHORED
	if property.name in ["profile", "cliff_height"] and not authored:
		property.usage &= ~PROPERTY_USAGE_EDITOR
	if authored and (property.name.begins_with("minimum_") or property.name.begins_with("maximum_")
			or property.name in ["transition_length", "shoreline_seed"]):
		property.usage &= ~PROPERTY_USAGE_EDITOR


func _nearest_coast(point: Vector2) -> Coast:
	var closest := coasts[0]
	var best := INF
	for coast in coasts:
		var distance := point.distance_squared_to(coast.curve.get_closest_point(point))
		if distance < best:
			closest = coast
			best = distance
	return closest


func _prepare_segments(coast: Coast) -> void:
	if layout == Layout.PROCEDURAL:
		var length := coast.curve.get_baked_length() / _diameter
		var scores := PackedFloat32Array()
		var samples := maxi(1, ceili(length * 6.0))
		for i in samples:
			scores.append(_exposure((i + 0.5) * length / samples, coast))
		coast.segments.generate(length, coast.closed, shoreline_seed,
				Vector2(minimum_playa_length, maximum_playa_length),
				Vector2(minimum_cliff_length, maximum_cliff_length),
				Vector2(minimum_playa_width, maximum_playa_width),
				Vector2(minimum_cliff_height, maximum_cliff_height),
				transition_length, scores, _exposure(length * 0.5, coast))
		var count := ceili(coast.curve.get_baked_length() * 12.0 / _diameter)
		# A closed loop already includes the seam at offset zero.
		for i in (count if coast.closed else count + 1):
			var offset := i * coast.curve.get_baked_length() / count
			coast.samples.append(coast.curve.sample_baked(offset))
			coast.sections.append(coast.segments.sample(offset / _diameter))
		if coast.segments.fallback:
			push_warning("Shoreline length cannot fit the specified ranges. Using one continuous profile.")


func _refresh_segments() -> void:
	if is_node_ready() and layout == Layout.PROCEDURAL:
		_preview()


func _section(coast: Coast, point: Vector2, distance := 0.0) -> Vector3:
	if layout == Layout.AUTHORED:
		return Vector3(beach_width(point.x), rock_weight(point), cliff_height)
	var sample := coast.segments.sample(coast.curve.get_closest_offset(point) / _diameter)
	# Inside a headland the closest point can jump between opposite banks.
	# Broaden the blend inland without moving the shoreline boundaries.
	if distance > 0.0 and distance < maxf(0.94, maximum_playa_width * _diameter + 0.36):
		var radius := 1.65 * distance + 0.12 * _diameter
		var weighted := Vector3.ZERO
		var total := 0.0
		for i in coast.samples.size():
			var d2 := point.distance_squared_to(coast.samples[i])
			if d2 < radius * radius:
				var weight := 1.0 - d2 / (radius * radius)
				weighted += coast.sections[i] * weight * weight
				total += weight * weight
		if total > 0.0:
			sample = sample.lerp(weighted / total, smoothstep(0.0, 0.22 * _diameter, distance))
	sample.x *= _diameter
	return sample


# Compare the coast to a chord spanning two tiles. A protrusion toward
# water favors rock, as does a high native bank above the water surface.
func _exposure(offset: float, coast: Coast) -> float:
	var t := offset * _diameter
	var length := coast.curve.get_baked_length()
	var radius := minf(_diameter, length * 0.25) if coast.closed else minf(_diameter, minf(t, length - t))
	var point := coast.curve.sample_baked(t)
	var a := coast.curve.sample_baked(fposmod(t - radius, length) if coast.closed else t - radius)
	var b := coast.curve.sample_baked(fposmod(t + radius, length) if coast.closed else t + radius)
	var first := coast.curve.get_point_position(0)
	var normal := (coast.curve.get_point_position(1) - first).orthogonal()
	var side := signf(normal.dot(coast.water_side - first))
	var outward := (b - a).normalized().orthogonal() * side
	var bend := (point - (a + b) * 0.5).dot(outward) / _diameter
	var nearest := INF
	var rise := 0.0
	for top in _bank_tops:
		var distance := point.distance_squared_to(Vector2(top.x, top.z))
		if distance < nearest:
			nearest = distance
			rise = (top.y - _water[0].y) / _diameter
	return clampf(bend * 2.5 + rise - 0.36, -1.0, 1.0)


func _place_palms(surfaces: Dictionary, land_seed: int) -> void:
	for child in _palms.get_children():
		child.free()
	var centers := PackedVector2Array([Vector2(3.2, 4.95), Vector2(5.85, 3.95), Vector2(8.7, 5.85)])
	var transforms := CoastalPlacement.new().palms(
		surfaces, land_seed, centers, PALM_GROUP_RADIUS, palm_scale, terrain.scale)
	for i in transforms.size():
		var tree := MeshInstance3D.new()
		tree.mesh = _palm_meshes[i % _palm_meshes.size()]
		tree.transform = transforms[i]
		_palms.add_child(tree)
