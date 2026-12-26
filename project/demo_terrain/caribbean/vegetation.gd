@tool
extends Node3D

const Flora := preload("flora.gd")
const VARIANTS := {"Tree": 5, "Shrub": 4, "Banana": 3, "Mangrove": 2, "Grass": 3, "Frond": 2}

var placements := {}
var _batches := {}


func populate(surfaces: Dictionary, land_seed: int, level: float, palms: Node3D, sheltered: Callable) -> void:
	var positions := PackedVector3Array()
	for palm: Node3D in palms.get_children():
		positions.append(palm.position)
	placements = CoastalPlacement.new().vegetation(
		surfaces, land_seed, level, positions, get_parent().scale, VARIANTS, sheltered)
	for kind: String in VARIANTS:
		for variant in VARIANTS[kind]:
			var id := kind + str(variant)
			if not _batches.has(id):
				var batch := MultiMeshInstance3D.new()
				batch.name = id
				batch.multimesh = MultiMesh.new()
				batch.multimesh.transform_format = MultiMesh.TRANSFORM_3D
				batch.multimesh.mesh = Flora.build(kind, variant)
				add_child(batch)
				_batches[id] = batch.multimesh

	for id: String in placements:
		var mesh: MultiMesh = _batches[id]
		mesh.instance_count = placements[id].size()
		for i in mesh.instance_count:
			mesh.set_instance_transform(i, placements[id][i])
