@tool
extends Node3D

const Models := preload("res://assets/caribbean/models.gd")

var placements := {}
var _batches := {}
var _variants := {}


func populate(surfaces: Dictionary, land_seed: int, level: float, palms: Node3D, profile: CoastalProfile) -> void:
	if _batches.is_empty():
		for kind: String in Models.FLORA:
			var models: Array = Models.FLORA[kind]
			_variants[kind] = models.size()
			for i in models.size():
				var batch := MultiMeshInstance3D.new()
				batch.name = kind + str(i)
				batch.multimesh = MultiMesh.new()
				batch.multimesh.transform_format = MultiMesh.TRANSFORM_3D
				batch.multimesh.mesh = Models.mesh(models[i])
				add_child(batch)
				_batches[String(batch.name)] = batch.multimesh

	var positions := PackedVector3Array()
	for palm: Node3D in palms.get_children():
		positions.append(palm.position)
	placements = CoastalPlacement.new().vegetation(
		surfaces, land_seed, level, positions, get_parent().scale, _variants, profile)
	for id: String in placements:
		var mesh: MultiMesh = _batches[id]
		mesh.instance_count = placements[id].size()
		for i in mesh.instance_count:
			mesh.set_instance_transform(i, placements[id][i])
