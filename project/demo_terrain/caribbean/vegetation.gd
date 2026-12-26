@tool
extends Node3D

const Models := preload("res://assets/caribbean/models.gd")

var placements := {}
var _instances := CoastalInstances.new()
var _models := {}


func populate(surfaces: Dictionary, land_seed: int, level: float, palms: Node3D, profile: CoastalProfile) -> void:
	if _models.is_empty():
		for kind: String in Models.FLORA:
			var meshes: Array[ArrayMesh] = []
			for scene: PackedScene in Models.FLORA[kind]:
				meshes.append(Models.mesh(scene))
			_models[kind] = meshes
	placements = _instances.vegetation(self, palms, surfaces, land_seed, level, profile, _models)
