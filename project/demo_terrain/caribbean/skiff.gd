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
var _beached := false


static func build(beached := false) -> ArrayMesh:
	var skiff := new()
	skiff._beached = beached
	skiff._rng.seed = 713
	skiff._tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	skiff._tool.set_smooth_group(-1)
	skiff._hull()
	skiff._interior()
	if beached:
		skiff._fishing_net()
		skiff._outboard()
	else:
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
	if _beached:
		paint = [
			Color("743731"), Color("ac4535"), Color("e5684d"), Color("92372c"),
			WHITE, Color("fae3b8"), WOOD, DARK_WOOD, Color("e5cda4"),
			Color("b58862"), DARK_WOOD,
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


func _fishing_net() -> void:
	# Alternate half-mesh offsets to form diamonds. The folds gather over the
	# middle thwart, run across the gunwale and hang down the outside.
	var drape := [
		Vector2(-48, 41), Vector2(-42, 48), Vector2(-36, 54), Vector2(-30, 55),
		Vector2(-24, 50), Vector2(-18, 46), Vector2(-12, 50), Vector2(-6, 59),
		Vector2(0, 64), Vector2(6, 62), Vector2(12, 55), Vector2(18, 49),
		Vector2(24, 47), Vector2(30, 53), Vector2(36, 60), Vector2(42, 62),
		Vector2(48, 55), Vector2(54, 51), Vector2(60, 53), Vector2(66, 59),
		Vector2(72, 65), Vector2(78, 66), Vector2(84, 64), Vector2(90, 63),
		Vector2(96, 62), Vector2(101, 57), Vector2(103, 50), Vector2(103, 43),
		Vector2(103, 36), Vector2(103, 29), Vector2(103, 22),
	]
	var previous := PackedVector3Array()
	var twine := Color("267471")
	for row in drape.size():
		var line := PackedVector3Array()
		for knot in 15:
			var x := (knot - 7) * 11.0 + (row % 2) * 5.5
			var fold := sin(x * 0.12 + row * 0.28)
			var point := Vector3(x - 25, drape[row].y, drape[row].x)
			point.y += 3.0 * fold + 2.0 * sin(x * 0.06)
			if row > 24:
				point.z += 3.0 * fold
				point.y -= 5.0 * sin(x * 0.09)
			line.append(point)
			if row > 0:
				_tube(previous[knot], point, 0.86, twine, 4)
				var neighbor := knot + (1 if row % 2 else -1)
				if neighbor >= 0 and neighbor < previous.size():
					_tube(previous[neighbor], point, 0.86, twine, 4)
			if knot > 0 and row in [0, 22, 30]:
				_tube(line[knot - 1], point, 1.8, ROPE)
			if row == 22 and knot % 2 == 0:
				var tint := Color("ff9b27") if knot % 4 == 0 else WHITE
				_tube(point - Vector3.RIGHT * 5, point + Vector3.RIGHT * 5, 5.5, tint)
		previous = line


func _outboard() -> void:
	var metal := Color("606c72")
	var casing := Color("253641")
	var rubber := Color("161f27")
	# Twin clamps straddle the transom. The raised leg clears the sand.
	for side: int in [-1, 1]:
		_box(Vector3(-264, 73, side * 15), Vector3(30, 6, 8), metal)
		_box(Vector3(-251, 60, side * 15), Vector3(5, 25, 8), metal)
		_box(Vector3(-278, 63, side * 15), Vector3(6, 29, 8), metal)
		_tube(Vector3(-250, 55, side * 15), Vector3(-241, 55, side * 15), 3, rubber)
	_tube(Vector3(-282, 69, -23), Vector3(-282, 69, 23), 8, casing)
	_box(Vector3(-291, 78, 0), Vector3(22, 24, 26), casing)
	_box(Vector3(-301, 91, 0), Vector3(46, 10, 36), rubber)
	_box(Vector3(-301, 105, 0), Vector3(48, 18, 38), casing)
	_box(Vector3(-301, 116, 0), Vector3(47, 5, 37), WHITE)
	_box(Vector3(-301, 121, 0), Vector3(41, 5, 32), WHITE)
	for slot in 4:
		_box(Vector3(-325, 99 + slot * 4, 0), Vector3(1, 2, 24), rubber)
	_tube(Vector3(-280, 88, -12), Vector3(-216, 95, -25), 3, metal)
	_tube(Vector3(-224, 94, -23), Vector3(-199, 97, -28), 5, rubber)
	var hub := Vector3(-372, 69, 0)
	_tube(Vector3(-299, 76, 0), hub, 9, casing)
	_box(hub + Vector3(12, 5, 0), Vector3(5, 36, 44), metal)
	_box(hub - Vector3(10, 4, 0), Vector3(17, 5, 5), casing)
	_tube(hub, hub + Vector3.DOWN * 17, 7, metal)
	for blade in 3:
		var direction := Vector3.RIGHT.rotated(Vector3.UP, blade * TAU / 3)
		var edge := direction.cross(Vector3.UP) * 7
		var root := hub + Vector3.DOWN * 12 + direction * 5
		var tip := root + direction * 15 + edge * 0.45
		_quad(root - edge * 0.45, root + edge * 0.45, tip + edge, tip - edge, metal)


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


func _tube(start: Vector3, end: Vector3, radius: float, tint: Color, sides := 8) -> void:
	var axis := (end - start).normalized()
	var side := axis.cross(Vector3.UP).normalized() * radius
	if side.is_zero_approx():
		side = Vector3.RIGHT * radius
	var up := side.cross(axis).normalized() * radius
	# Overlap the short rope segments at their bends.
	if tint == ROPE:
		start -= axis * 0.8
		end += axis * 0.8
	for i in sides:
		var a := TAU * i / sides
		var b := TAU * (i + 1) / sides
		var first := side * cos(a) + up * sin(a)
		var second := side * cos(b) + up * sin(b)
		_quad(start + first, start + second, end + second, end + first, tint)
		if _beached and sides == 8 and tint != ROPE:
			_quad(start, start + second, start + first, start, tint)
			_quad(end, end + first, end + second, end, tint)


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
