@tool
extends RefCounted

# Explicit dependencies also include the models in scene-only exports.
const SKIFF := preload("skiff.glb")
const BEACHED_SKIFF := preload("beached_skiff.glb")
const PALMS := [
	preload("palm0.glb"),
	preload("palm1.glb"),
	preload("palm2.glb"),
	preload("palm3.glb"),
	preload("palm4.glb"),
]
const FLORA := {
	"Tree": [
		preload("tree0.glb"),
		preload("tree1.glb"),
		preload("tree2.glb"),
		preload("tree3.glb"),
		preload("tree4.glb"),
	],
	"Shrub": [
		preload("shrub0.glb"),
		preload("shrub1.glb"),
		preload("shrub2.glb"),
		preload("shrub3.glb"),
	],
	"Banana": [
		preload("banana0.glb"),
		preload("banana1.glb"),
		preload("banana2.glb"),
	],
	"Mangrove": [
		preload("mangrove0.glb"),
		preload("mangrove1.glb"),
	],
	"Grass": [
		preload("grass0.glb"),
		preload("grass1.glb"),
		preload("grass2.glb"),
	],
	"Frond": [
		preload("frond0.glb"),
		preload("frond1.glb"),
	],
}


static func mesh(scene: PackedScene) -> ArrayMesh:
	var model := scene.instantiate()
	var part := model.get_child(0) as MeshInstance3D
	var result := part.mesh as ArrayMesh
	model.free()
	return result
