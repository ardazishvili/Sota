@tool
extends Control

const TILE_COLOR := Color("455968")
const HIGHLIGHT := Color("efa355")
const RIVER_COLOR := Color("56bcec")

var polygons := {}
var centers := {}
var rivers := []
var finding := {}
var bounds := Rect2()


func _project(point: Array) -> Vector2:
	return Vector2(point[0], point[2])


func show_finding(snapshot: Dictionary, selected: Dictionary) -> void:
	polygons.clear()
	centers.clear()
	rivers.clear()
	finding = selected
	var tiles: Variant = snapshot.get("base_geometry")
	if tiles == null:
		return
	for tile in tiles:
		var id: int = tile[0]
		var geometry: Array = tile[1]
		centers[id] = _project(geometry[0])
		var corners := PackedVector2Array()
		for position in geometry[1]:
			var point := _project(position)
			bounds = Rect2(point, Vector2.ZERO) if polygons.is_empty() and corners.is_empty() else bounds.expand(point)
			corners.append(point)
		polygons[id] = corners
	var surface: Variant = snapshot.get("river_surface_geometry")
	if surface == null:
		return
	for triangle in surface:
		rivers.append(PackedVector2Array([_project(triangle[0]), _project(triangle[1]), _project(triangle[2])]))
	queue_redraw()


func _draw() -> void:
	if polygons.is_empty() or not bounds.has_area() or size.x <= 24 or size.y <= 24:
		return
	var zoom := minf((size.x - 24) / bounds.size.x, (size.y - 24) / bounds.size.y)
	draw_set_transform(size / 2 - bounds.get_center() * zoom, 0, Vector2.ONE * zoom)
	var affected: Array = finding.get("tiles", []).duplicate()
	for segment in finding.get("segments", []):
		affected.append_array(segment)
	for id in polygons:
		var outline: PackedVector2Array = polygons[id]
		if outline.size() < 3:
			continue
		draw_colored_polygon(outline, HIGHLIGHT if id in affected else TILE_COLOR)
		outline.append(outline[0])
		draw_polyline(outline, Color("202932"), 1.0 / zoom)
	for triangle in rivers:
		draw_colored_polygon(triangle, RIVER_COLOR)
	for segment in finding.get("segments", []):
		if centers.has(segment[0]) and centers.has(segment[1]):
			draw_line(centers[segment[0]], centers[segment[1]], Color.WHITE, 2.0 / zoom)
			draw_circle(centers[segment[1]], 4.0 / zoom, Color.WHITE)
	if finding.has("location"):
		draw_circle(_project(finding.location), 5.0 / zoom, Color.WHITE)
