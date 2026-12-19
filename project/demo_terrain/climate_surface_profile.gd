@tool
extends Resource

## A ground surface for one or more climate land covers.
@export var ground_texture: Texture2D:
	set(value):
		ground_texture = value
		emit_changed()
## Texture repeats per terrain unit in the grid's X and Z directions.
@export var texture_scale := Vector2.ONE:
	set(value):
		texture_scale = value
		emit_changed()
@export var tint := Color.WHITE:
	set(value):
		tint = value
		emit_changed()
## Higher values soften fine texture detail.
@export_range(0.0, 5.0, 0.1) var texture_mipmap_bias := 0.0:
	set(value):
		texture_mipmap_bias = value
		emit_changed()
## Blend toward the palette color while keeping broad tonal variation from the texture.
@export_range(0.0, 1.0, 0.05) var palette_blend := 0.0:
	set(value):
		palette_blend = value
		emit_changed()
