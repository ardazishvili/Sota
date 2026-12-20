@tool
extends HexagonalRidgeHexGrid


static func tile_centers(tiles: Array) -> PackedVector3Array:
	var centers := PackedVector3Array()
	for tile: Array in tiles:
		var center := Vector3.ZERO
		var corners: PackedVector3Array = tile[1]
		for corner in corners:
			center += corner
		centers.append(center / corners.size())
	return centers
