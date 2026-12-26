@tool
extends RefCounted

# Model dimensions in millimetres. Each station gives the gunwale's X, Y and half-beam.
const STATIONS := [
	Vector3(-265, 70, 65), Vector3(-230, 66, 75), Vector3(-175, 62, 85),
	Vector3(-110, 60, 91), Vector3(-45, 59, 94), Vector3(20, 59, 94),
	Vector3(85, 60, 89), Vector3(140, 63, 78), Vector3(190, 68, 61),
	Vector3(225, 74, 40), Vector3(250, 80, 19), Vector3(265, 85, 0),
]
const WHITE := Color("fff3dc")
const TEAL := Color("1cb6b0")
const TRIM := Color("174d56")
const WOOD := Color("c4844b")
const DARK_WOOD := Color("744531")
const ROPE := Color("e6c286")

var _tool := SurfaceTool.new()
var _rng := RandomNumberGenerator.new()


static func build() -> ArrayMesh:
	var skiff := new()
	skiff._rng.seed = 713
	skiff._tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	skiff._tool.set_smooth_group(-1)
	skiff._hull()
	skiff._interior()
	skiff._oars()
	skiff._bow_line()
	skiff._tool.generate_normals()
	skiff._tool.index()
	return skiff._tool.commit()


# The stem rakes forward as the planks rise. Continue the profile over the
# gunwale and down the inside so the open hull has a visible wall thickness.
func _profile(station: Vector3) -> PackedVector3Array:
	var x := station.x
	var y := station.y
	var beam := station.z
	var rake := maxf(0.0, x - 140.0) * 0.39
	var keel := -40.0 + maxf(0.0, absf(x) - 125.0) * 0.16
	return PackedVector3Array([
		Vector3(x - rake, keel, 0),
		Vector3(x - rake, keel + 9, beam * 0.56),
		Vector3(x - rake * 0.75, y - 64, beam * 0.78),
		Vector3(x - rake * 0.45, y - 33, beam * 0.91),
		Vector3(x - rake * 0.40, y - 30, beam * 0.92),
		Vector3(x - rake * 0.12, y - 10, beam * 0.99),
		Vector3(x, y, beam),
		Vector3(x, y, maxf(0.0, beam - 9)),
		Vector3(x, y - 8, maxf(0.0, beam - 9)),
		Vector3(x - rake * 0.75, y - 64, beam * 0.68),
		Vector3(x - rake, keel + 15, beam * 0.50),
		Vector3(x - rake, keel + 15, 0),
	])


func _hull() -> void:
	var paint := [
		TRIM, Color("137d81"), TEAL, TRIM, WHITE, TRIM,
		WOOD, DARK_WOOD, Color("79beb3"), Color("397d79"), DARK_WOOD,
	]
	var previous := _profile(STATIONS[0])
	for i in range(1, STATIONS.size()):
		var current := _profile(STATIONS[i])
		for j in paint.size():
			var tint: Color = paint[j]
			for side: int in [-1, 1]:
				var mirror := Vector3(1, 1, side)
				var a := previous[j] * mirror
				var b := current[j] * mirror
				var c := current[j + 1] * mirror
				var d := previous[j + 1] * mirror
				_quad(a, b, c, d, tint.darkened(_rng.randf_range(0.0, 0.055)), side > 0)
				if j in [2, 4, 5] and i < STATIONS.size() - 1:
					_chips(a, b, c, d, side > 0)
		previous = current

	var stern := _profile(STATIONS[0])
	for j in 6:
		var low := stern[j]
		var high := stern[j + 1]
		_quad(low * Vector3(1, 1, -1), low, high, high * Vector3(1, 1, -1), paint[j])
	_box(Vector3(-258, 40, 0), Vector3(12, 52, 99), WOOD)
	_box(Vector3(-258, 68, 0), Vector3(12, 4.5, 124), WOOD)


func _chips(a: Vector3, b: Vector3, c: Vector3, d: Vector3, reverse: bool) -> void:
	# Small irregular flecks of exposed timber along the painted strakes.
	var offset := (b - a).cross(d - a).normalized() * (0.25 if reverse else -0.25)
	for i in 3:
		var t := _rng.randf_range(0.05, 0.87)
		var h := _rng.randf_range(0.05, 0.86)
		var start := a.lerp(d, h).lerp(b.lerp(c, h), t) + offset
		var along := (b - a).normalized() * _rng.randf_range(2.0, 8.0)
		var across := (d - a).normalized() * _rng.randf_range(0.7, 2.4)
		_quad(start, start + along, start + along * 0.65 + across,
				start + along * 0.15 + across * 0.7, WOOD, reverse)


func _interior() -> void:
	# Fit the raised floor to the inside of the hull at each station.
	var previous := _floor_edge(STATIONS[0])
	for i in range(1, STATIONS.size()):
		var current := _floor_edge(STATIONS[i])
		for plank in 9:
			var left := (plank - 4.5) / 4.5
			var right := (plank - 3.5) / 4.5
			var tint := WOOD.darkened(0.22 + plank % 2 * 0.07)
			_quad(previous * Vector3(1, 1, left), current * Vector3(1, 1, left),
					current * Vector3(1, 1, right), previous * Vector3(1, 1, right), tint)
		previous = current
	for seat: Vector2 in [Vector2(-164, 151), Vector2(-30, 167), Vector2(115, 144)]:
		_box(Vector3(seat.x, 34, 0), Vector3(42, 8, seat.y), WOOD)
		for side: int in [-1, 1]:
			_box(Vector3(seat.x, 27, side * (seat.y * 0.5 - 8)), Vector3(28, 8, 13), DARK_WOOD)
			_box(Vector3(seat.x, 38, side * (seat.y * 0.5 - 12)), Vector3(4, 1, 4), TRIM)
			_box(Vector3(seat.x + side * 14, 38, 0), Vector3(1, 0.4, seat.y - 7), WOOD.darkened(0.13))


func _floor_edge(station: Vector3) -> Vector3:
	var profile := _profile(station)
	var low := profile[9] if profile[9].y <= 14 else profile[10]
	var high := profile[8] if profile[9].y <= 14 else profile[9]
	var edge := low.lerp(high, inverse_lerp(low.y, high.y, 14))
	edge.z *= 1.04
	return edge


func _oars() -> void:
	for side: int in [-1, 1]:
		var grip := Vector3(142, 43, side * 35)
		var neck := Vector3(-105, 43, side * 44)
		var tip := Vector3(-212, 43, side * 48)
		_tube(grip, neck, 4.5, WOOD.lightened(0.25))
		_tube(grip, grip + Vector3(18, 0, 0), 5, DARK_WOOD)
		var edge := Vector3(0, 0, 15)
		var stripe := tip + Vector3(17, 0, 0)
		_quad(neck - edge * 0.3, stripe - edge, stripe + edge, neck + edge * 0.3, WOOD, true)
		_quad(tip - edge, stripe - edge, stripe + edge, tip + edge, WHITE)


func _bow_line() -> void:
	_box(Vector3(185, 56, 0), Vector3(43, 7, 84), DARK_WOOD)
	_box(Vector3(210, 65, 0), Vector3(10, 14, 10), DARK_WOOD)
	_box(Vector3(210, 73, 0), Vector3(9, 5, 37), WOOD)
	var previous := Vector3(210, 71, 0)
	for i in range(1, 37):
		var angle := TAU * i / 12.0
		var point := Vector3(184 + cos(angle) * 17, 61 + i * 0.14, sin(angle) * 21)
		_tube(previous, point, 2.4, ROPE)
		previous = point


func _tube(start: Vector3, end: Vector3, radius: float, tint: Color) -> void:
	var axis := (end - start).normalized()
	var side := axis.cross(Vector3.UP).normalized() * radius
	var up := side.cross(axis).normalized() * radius
	# Overlap the short rope segments at their bends.
	if tint == ROPE:
		start -= axis * 0.8
		end += axis * 0.8
	for i in 8:
		var a := TAU * i / 8.0
		var b := TAU * (i + 1) / 8.0
		var first := side * cos(a) + up * sin(a)
		var second := side * cos(b) + up * sin(b)
		_quad(start + first, start + second, end + second, end + first, tint)


func _box(center: Vector3, size: Vector3, tint: Color) -> void:
	var x := Vector3.RIGHT * size.x * 0.5
	var y := Vector3.UP * size.y * 0.5
	var z := Vector3.BACK * size.z * 0.5
	for side: int in [-1, 1]:
		for face: Array in [[x, y, z], [y, z, x], [z, x, y]]:
			var origin: Vector3 = center + face[0] * side
			var u: Vector3 = face[1]
			var v: Vector3 = face[2]
			_quad(origin - u - v, origin + u - v, origin + u + v, origin - u + v, tint, side > 0)


func _quad(a: Vector3, b: Vector3, c: Vector3, d: Vector3, tint: Color, reverse := false) -> void:
	_tool.set_color(tint)
	# The two halves meet at the stem and keel.
	if a != b and b != c:
		_tool.add_vertex(a * 0.001)
		_tool.add_vertex((c if reverse else b) * 0.001)
		_tool.add_vertex((b if reverse else c) * 0.001)
	if a != d and c != d:
		_tool.add_vertex(a * 0.001)
		_tool.add_vertex((d if reverse else c) * 0.001)
		_tool.add_vertex((c if reverse else d) * 0.001)
