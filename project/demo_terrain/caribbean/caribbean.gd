@tool
extends Node3D

# North to south, in HexagonalRidgeHexGrid traversal order.
# P = land, W = ocean.
const Skiff := preload("skiff.gd")
const Palm := preload("palm.gd")
const Vegetation := preload("vegetation.gd")
const Shoreline := preload("shoreline.gd")
const Segments := preload("segments.gd")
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
	var segments := Segments.new()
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
	# Let bounced light show through the overlapping canopy shadows.
	$Sun.shadow_opacity = 0.66
	terrain.set_biomes("".join(rows), RINGS)
	_vegetation.name = "Vegetation"
	terrain.add_child(_vegetation, false, Node.INTERNAL_MODE_BACK)
	_vegetation.visible = vegetation_enabled
	_palms.name = "Palms"
	terrain.add_child(_palms, false, Node.INTERNAL_MODE_BACK)
	_palms.visible = palms_enabled
	for i in Palm.LEANS.size():
		_palm_meshes.append(Palm.build(i))
	var features := terrain.get_water_feature_preview()
	outlines = Shoreline.trace(terrain.get_biome_preview_tiles(), features.shorelines)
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
	_water = Shoreline.water_fan(geometry.water_vertices, terrain.get_divisions())
	_build_boats()
	_update_water()
	_diameter = terrain.get_diameter()
	var tops := {}
	for triangles: PackedVector3Array in geometry.shore_banks_by_id.values():
		for vertex in triangles:
			if vertex.y > _water[0].y:
				tops[Shoreline.key(vertex)] = vertex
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
	_boat.mesh = Skiff.build()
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
	_beached.mesh = Skiff.build(true)
	var paint := ShaderMaterial.new()
	paint.shader = _boat_material.shader
	paint.set_shader_parameter("effects", false)
	_beached.material_override = paint
	terrain.add_child(_beached, false, Node.INTERNAL_MODE_BACK)


func _moor_boat() -> void:
	var mooring := Vector2(8.31, 7.26)
	if layout == Layout.PROCEDURAL:
		# The mainland is open, so segment offsets start at the first point.
		var coast := coasts[0]
		var shortest := INF
		var target := mooring
		for run: Dictionary in coast.segments.runs:
			if not run.rock and run.length < shortest:
				shortest = run.length
				target = coast.curve.sample_baked((run.start + 0.5 * run.length) * _diameter)
		# Stay outside the breaker band and leave room for the hull at
		# the edge of the map. Prefer water facing sand in a narrow cove.
		var best := INF
		var vertices: PackedVector3Array = _water_arrays[Mesh.ARRAY_VERTEX]
		var depths: PackedVector2Array = _water_arrays[Mesh.ARRAY_TEX_UV]
		for i in vertices.size():
			if _water_sources[i] != i or depths[i].y < 0.78 or depths[i].y > 1.15:
				continue
			var point := Vector2(vertices[i].x, vertices[i].z)
			var score := point.distance_squared_to(target)
			if score >= best:
				continue
			var r := point.y / 0.75 - RINGS
			var q := point.x / (sqrt(3.0) * 0.5) - RINGS - 0.5 * r
			if maxf(absf(q), maxf(absf(r), absf(q + r))) > RINGS - 0.25:
				continue
			var shore := coast.curve.get_closest_point(point)
			score += 2.0 * _section(coast, shore).y
			if score < best:
				best = score
				mooring = point
	_boat.position = Vector3(mooring.x, _water[0].y, mooring.y)
	for material: ShaderMaterial in [_boat_material, _ocean_material]:
		material.set_shader_parameter("mooring", mooring)


func _beach_boat(surfaces: Dictionary) -> void:
	var coast := coasts[0]
	var curve := coast.curve
	var length := curve.get_baked_length()
	var first := curve.get_point_position(0)
	var normal := (curve.get_point_position(1) - first).orthogonal()
	var inland := -signf(normal.dot(coast.water_side - first))
	var mooring := Vector2(_boat.position.x, _boat.position.z)
	var best := -INF
	var landing := Vector2.ZERO
	var bow := Vector2.ZERO
	# Favor broad, straight sand away from the mooring and the map edges.
	for i in range(5, floori(length / 0.1) - 5):
		var t := i * 0.1
		var point := curve.sample_baked(t)
		var section := _section(coast, point)
		if section.x < 0.23 or section.y > 0.05 or point.distance_to(mooring) < 1.0:
			continue
		# Allow room for the bow and its angled approach on either side
		# of the landing, including the blend from sand to rock.
		if _section(coast, curve.sample_baked(t - 0.44)).y > 0.06 or _section(coast, curve.sample_baked(t + 0.44)).y > 0.06:
			continue
		var chord := curve.sample_baked(t + 0.33) - curve.sample_baked(t - 0.33)
		if chord.length() < 0.60:
			continue
		var score := section.x + 2.0 * chord.length() + 0.12 * minf(point.distance_to(mooring), 4.5)
		if score > best:
			best = score
			landing = point
			bow = (chord.normalized().orthogonal() * inland).rotated(-0.54)

	_beached.visible = false
	_ocean_material.set_shader_parameter("has_landing", false)
	if best == -INF:
		return # A rock-only profile has nowhere to pull a boat ashore.

	# Rest the forward keel on a rendered triangle, compensating for the
	# grid's vertical scale so the hull keeps its original proportions.
	var contact := landing + bow * 0.16
	var ray := Vector3(contact.x, 3.0, contact.y)
	for tile: MeshInstance3D in surfaces:
		if tile.mesh.get_aabb().intersects_segment(ray, ray + Vector3.DOWN * 5.0) == null:
			continue
		var v: PackedVector3Array = surfaces[tile][Mesh.ARRAY_VERTEX]
		for i in range(0, v.size(), 3):
			var hit: Variant = Geometry3D.ray_intersects_triangle(ray, Vector3.DOWN, v[i], v[i + 1], v[i + 2])
			if hit == null:
				continue
			var rise: float = (hit.y - _water[0].y) * terrain.scale.y
			# The keel sits 0.028 below the centerline at the contact.
			# Hold the stern 0.014 above still water as the bow rises.
			var pitch := (rise + 0.028 - 0.014) / (0.16 + 0.25)
			var forward := Vector3(bow.x, pitch, bow.y).normalized()
			var side := forward.cross(Vector3.UP).normalized()
			var basis_on_sand := Basis(forward, side.cross(forward), side)
			_beached.basis = basis_on_sand.scaled(Vector3.ONE / terrain.scale)
			var height := 0.014 + 0.25 * forward.y
			_beached.position = Vector3(landing.x, _water[0].y + height / terrain.scale.y, landing.y)
			_beached.visible = true
			_ocean_material.set_shader_parameter("has_landing", true)
			_ocean_material.set_shader_parameter("landing", Vector4(landing.x, landing.y, bow.x, bow.y))
			return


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
		var points := Shoreline.sample_coast(path, terrain.get_divisions(), displacement, targets)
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
		slopes.append_array(Shoreline.slope(points, level, coast.water_side))
	var coordinates := {}
	var relief := FastNoiseLite.new()
	relief.seed = shoreline_seed if layout == Layout.PROCEDURAL else 202
	# Shift every ground layer together, independent of the water controls.
	var offset := Vector2.ZERO
	if relief.seed != 202:
		var rng := RandomNumberGenerator.new()
		rng.seed = relief.seed
		offset = Vector2(rng.randf(), rng.randf()) * 32.0
	banks.material_override.set_shader_parameter("ground_offset", offset)
	var crest := FastNoiseLite.new()
	crest.seed = relief.seed + 17
	crest.frequency = 1.15 / _diameter
	crest.fractal_octaves = 2
	relief.frequency = 4.5
	relief.fractal_octaves = 3
	var surfaces := {}
	var normals := {}
	for tile: MeshInstance3D in _land:
		var original: SotaMesh = _land[tile]
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		var vertices := Shoreline.deform(original.get_vertices(), targets)
		var beach := PackedVector2Array()
		var rock := PackedVector2Array()
		for i in vertices.size():
			var vertex := vertices[i]
			var id := Shoreline.key(vertex)
			if not coordinates.has(id):
				var point := Vector2(vertex.x, vertex.z)
				var coast := _nearest_coast(point)
				var distance := point.distance_to(coast.curve.get_closest_point(point))
				var section := _section(coast, point, distance)
				var roughness := relief.get_noise_2dv(point)
				# Combine broad rises along the coast with smaller ledges.
				var rise := crest.get_noise_2dv(point) + 0.27 * roughness
				var fraction := smoothstep(-0.56, 0.56, rise)
				var top := section.z * lerpf(0.65, 1.35, fraction)
				if layout == Layout.PROCEDURAL:
					var height := lerpf(minimum_cliff_height, maximum_cliff_height, fraction)
					top = lerpf(section.z, height, 0.8)
				coordinates[id] = [Vector4(distance, section.x, section.y, roughness), top]
			var uv: Vector4 = coordinates[id][0]
			beach.append(Vector2(uv.x, uv.y))
			rock.append(Vector2(uv.z, uv.w))
			var sand := Shoreline.height(uv.x, uv.y, level, vertex.y)
			var ledge: float = level + coordinates[id][1] * smoothstep(0.0, 0.14 + 0.055 * uv.w, uv.x)
			var cliff := lerpf(ledge, vertex.y, smoothstep(0.28 + 0.08 * uv.w, 0.94, uv.x))
			vertices[i].y = lerpf(sand, cliff, uv.z)
		arrays[Mesh.ARRAY_TEX_UV2] = rock
		arrays[Mesh.ARRAY_TEX_UV] = beach
		arrays[Mesh.ARRAY_VERTEX] = vertices
		surfaces[tile] = arrays
		# Accumulate area-weighted normals across tile boundaries.
		for i in range(0, vertices.size(), 3):
			var a := vertices[i]
			var normal := (vertices[i + 2] - a).cross(vertices[i + 1] - a)
			for j in 3:
				var id := Shoreline.key(vertices[i + j])
				normals[id] = normals.get(id, Vector3.ZERO) + normal
	for tile: MeshInstance3D in surfaces:
		var arrays: Array = surfaces[tile]
		var smooth := PackedVector3Array()
		for vertex: Vector3 in arrays[Mesh.ARRAY_VERTEX]:
			smooth.append(normals[Shoreline.key(vertex)].normalized())
		arrays[Mesh.ARRAY_NORMAL] = smooth
		var preview := ArrayMesh.new()
		preview.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		preview.surface_set_material(0, banks.material_override)
		tile.mesh = preview
	banks.mesh = _bank_surface(slopes)
	_update_ocean()
	_moor_boat()
	_beach_boat(surfaces)
	_update_spray(level)
	_place_palms(surfaces, relief.seed)
	_vegetation.populate(surfaces, relief.seed, level, _palms, _sheltered)


func _sheltered(point: Vector2) -> bool:
	var coast := _nearest_coast(point)
	return _exposure(coast.curve.get_closest_offset(point) / _diameter, coast) < -0.22


func _bank_surface(vertices: PackedVector3Array) -> ArrayMesh:
	var strip := SurfaceTool.new()
	strip.begin(Mesh.PRIMITIVE_TRIANGLES)
	strip.set_smooth_group(-1)
	for vertex in vertices:
		var point := Vector2(vertex.x, vertex.z)
		var section := _section(_nearest_coast(point), point)
		strip.set_uv(Vector2(0.0, section.x))
		strip.set_uv2(Vector2(section.y, 0.0))
		strip.add_vertex(vertex)
	strip.generate_normals()
	return strip.commit()


# Draw once per seed, independent of vertex order. Zero offsets retain the
# authored bay, including the initial timing of its breaking waves.
class WaterPattern:
	var noise := FastNoiseLite.new()
	var phase := Vector3.ZERO
	var channel_shift := Vector2.ZERO
	var width := 1.0
	var ridge_shift := 0.0

	func _init(value: int) -> void:
		noise.seed = value
		noise.frequency = 0.84
		noise.fractal_octaves = 3
		if value == 202:
			return
		var rng := RandomNumberGenerator.new()
		rng.seed = value
		phase = Vector3(rng.randf(), rng.randf(), rng.randf()) * TAU
		channel_shift = Vector2(rng.randf_range(-0.74, 0.74), rng.randf_range(-0.59, 0.59))
		width = rng.randf_range(0.75, 1.27)
		ridge_shift = rng.randf_range(-0.43, 0.43)


# Return depth, reef cover and sandbank cover in terrain coordinates.
# The shallow shelf follows the displaced beach. The outer reef crosses
# the bay, leaving a winding passage from the larger playa to open water.
static func _seabed_sample(p: Vector2, distance: float, base: float, pattern: WaterPattern) -> Vector3:
	if distance <= 0.3:
		return Vector3(base, 0.0, 0.0)
	var broad := pattern.noise.get_noise_2dv(p)
	var detail := pattern.noise.get_noise_2dv(p * 3.8)
	var shelf := smoothstep(0.3, 0.95, distance)
	var axis := 5.5 + pattern.channel_shift.x + 0.48 * sin(2.2 * p.y + pattern.phase.x) + 0.25 * broad
	var channel := 1.0 - smoothstep(0.02, 0.66 * pattern.width + 0.14 * detail, absf(p.x - axis))
	var west := 3.2 + pattern.channel_shift.y + 0.53 * sin(2.5 * p.y + pattern.phase.y) + 0.36 * broad
	channel = maxf(channel, 0.64 * (1.0 - smoothstep(0.0, 0.46 / pattern.width, absf(p.x - west))))
	var bar := 1.14 + 0.32 * sin(1.7 * p.x + pattern.phase.z) + 0.42 * broad
	var bank := 1.0 - smoothstep(0.03, 0.49 + 0.22 * detail, absf(distance - bar))
	bank *= shelf * (1.0 - channel) * smoothstep(-0.65, 0.12, broad + 0.15)
	var ridge := 7.95 + pattern.ridge_shift + 0.33 * sin(1.6 * p.x + pattern.phase.y) + 0.38 * broad
	var reef := 1.0 - smoothstep(0.08, 0.56, absf(p.y - ridge + 0.18 * detail))
	reef *= smoothstep(-0.36, 0.16, broad + 0.55 * detail) * (1.0 - channel)
	reef *= smoothstep(1.35, 1.95, distance)
	var relief := 0.21 * channel - 0.205 * bank - (0.34 + 0.09 * detail) * reef
	var depth := base + shelf * (relief + 0.075 * broad + 0.025 * detail)
	return Vector3(maxf(depth, minf(base, 0.17)), reef, bank)


# Index the repeated fan vertices once per outline. A seed edit changes
# the relief and waves, but the distance to the beach remains the same.
func _cache_water_outline() -> void:
	_water_displacement = displacement
	var fan := Shoreline.deform(_water, targets)
	var vertices := Shoreline.water_rings(fan, terrain.get_divisions())
	var depths := PackedVector2Array()
	var samples := {}
	var near_points := {}
	_nearshore.clear()
	_water_sources.resize(vertices.size())
	for i in vertices.size():
		var vertex := vertices[i]
		var point := Vector2(vertex.x, vertex.z)
		if not samples.has(point):
			samples[point] = i
			var shore := _nearest_coast(point).curve.get_closest_point(point)
			var distance := point.distance_to(shore)
			var depth := vertex.y - Shoreline.height(-distance, 0.0, vertex.y, vertex.y)
			depths.append(Vector2(depth, distance))
			if distance <= 0.6:
				near_points[point] = shore
				if not _nearshore.has(shore):
					_nearshore[shore] = []
		else:
			depths.append(depths[samples[point]])
		_water_sources[i] = samples[point]
		if near_points.has(point):
			_nearshore[near_points[point]].append(i)
	_water_arrays.resize(Mesh.ARRAY_MAX)
	_water_arrays[Mesh.ARRAY_VERTEX] = vertices
	_water_arrays[Mesh.ARRAY_TEX_UV] = depths


func _rebuild_seafloor(selected: int) -> void:
	_active_water_seed = selected
	var pattern := WaterPattern.new(selected)
	for material: ShaderMaterial in [_ocean_material, banks.material_override, _spray_material, _boat_material]:
		material.set_shader_parameter("wave_phase", pattern.phase)
	_seafloor.material_override.set_shader_parameter("pattern_offset", Vector2(pattern.phase.x, pattern.phase.y))

	var vertices: PackedVector3Array = _water_arrays[Mesh.ARRAY_VERTEX]
	var depths: PackedVector2Array = _water_arrays[Mesh.ARRAY_TEX_UV]
	var profiles := PackedVector2Array()
	var cover := PackedColorArray()
	var floor_vertices := vertices.duplicate()
	for i in vertices.size():
		var source := _water_sources[i]
		if source == i:
			var point := Vector2(vertices[i].x, vertices[i].z)
			var bed := _seabed_sample(point, depths[i].y, depths[i].x, pattern)
			profiles.append(Vector2(0.0, bed.x))
			cover.append(Color(bed.y, bed.z, 0.0))
		else:
			profiles.append(profiles[source])
			cover.append(cover[source])
		floor_vertices[i].y -= profiles[i].y
	_water_arrays[Mesh.ARRAY_TEX_UV2] = profiles
	_water_arrays[Mesh.ARRAY_COLOR] = cover
	var floor_arrays := _water_arrays.duplicate()
	floor_arrays[Mesh.ARRAY_VERTEX] = floor_vertices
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
	# Each rock anchor emits a small fan of droplets. The shader handles
	# flight and timing so the editor and runtime never spawn particle nodes.
	var spray := SurfaceTool.new()
	spray.begin(Mesh.PRIMITIVE_TRIANGLES)
	var corners := [Vector2.ZERO, Vector2.RIGHT, Vector2.ONE,
			Vector2.ZERO, Vector2.ONE, Vector2.DOWN]
	var count := 0
	for coast in coasts:
		var curve := coast.curve
		var first := curve.get_point_position(0)
		var normal := (curve.get_point_position(1) - first).orthogonal()
		var side := signf(normal.dot(coast.water_side - first))
		var anchors := ceili(curve.get_baked_length() / 0.22)
		for i in anchors:
			var offset := (i + 0.5) * curve.get_baked_length() / anchors
			var point := curve.sample_baked(offset)
			if _section(coast, point).y < 0.8:
				continue
			var tangent := curve.sample_baked(offset + 0.03) - curve.sample_baked(offset - 0.03)
			var outward := tangent.normalized().orthogonal() * side
			for drop in 28:
				spray.set_uv2(outward)
				spray.set_color(Color(float(drop) / 28.0, 0.0, 0.0))
				for corner: Vector2 in corners:
					spray.set_uv(corner)
					spray.add_vertex(Vector3(point.x, level, point.y))
			count += 1
	_spray.mesh = spray.commit() if count else null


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
		coast.segments.generate(coast.curve.get_baked_length() / _diameter, coast.closed, shoreline_seed,
				Vector2(minimum_playa_length, maximum_playa_length),
				Vector2(minimum_cliff_length, maximum_cliff_length),
				Vector2(minimum_playa_width, maximum_playa_width),
				Vector2(minimum_cliff_height, maximum_cliff_height),
				transition_length, _exposure.bind(coast))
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
	# Sample the actual triangles behind the dry sand. A centroid lies on
	# the rendered plane even where the native terrain has been displaced.
	var sites := PackedVector3Array()
	for arrays: Array in surfaces.values():
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var uv: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
		var rock: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV2]
		for i in range(0, vertices.size(), 3):
			if rock[i].x > 0.25 or uv[i].x < 0.4 or uv[i].x > 1.85:
				continue
			var rim := (uv[i] + uv[i + 1] + uv[i + 2]) / 3.0
			if rim.x - rim.y < 0.15 or rim.x - rim.y > 0.93:
				continue
			var a := vertices[i]
			var b := vertices[i + 1]
			var c := vertices[i + 2]
			if absf((b - a).cross(c - a).normalized().y) < 0.92:
				continue
			sites.append((a + b + c) / 3.0)

	var rng := RandomNumberGenerator.new()
	rng.seed = land_seed
	var planted := PackedVector2Array()
	var spacing := 0.68 * PALM_GROUP_RADIUS
	for center: Vector2 in [Vector2(3.2, 4.95), Vector2(5.85, 3.95), Vector2(8.7, 5.85)]:
		for i in 3:
			var target := center + Vector2(rng.randf_range(-0.6, 0.6), rng.randf_range(-0.4, 0.4)) * PALM_GROUP_RADIUS
			var best := 1.45
			var found := -1
			for j in sites.size():
				var p := Vector2(sites[j].x, sites[j].z)
				var score := p.distance_squared_to(target)
				if score >= best:
					continue
				var clear := true
				for other in planted:
					if p.distance_squared_to(other) < spacing * spacing:
						clear = false
						break
				if clear:
					best = score
					found = j
			if found < 0:
				continue
			var tree := MeshInstance3D.new()
			tree.mesh = _palm_meshes[planted.size() % _palm_meshes.size()]
			tree.position = sites[found]
			tree.rotation.y = rng.randf_range(-PI, 0.0)
			tree.scale = Vector3.ONE * palm_scale * rng.randf_range(0.79, 1.04) / terrain.scale
			_palms.add_child(tree)
			planted.append(Vector2(tree.position.x, tree.position.z))
