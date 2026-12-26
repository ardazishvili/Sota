@tool
extends GPUParticles3D


func _ready() -> void:
	# Active particles keep an otherwise idle editor viewport redrawing.
	emitting = not Engine.is_editor_hint()
