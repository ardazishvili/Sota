@tool
extends Resource

@export_range(0.05, 12.0, 0.05, "or_greater") var runoff_threshold := 1.0:
	set(value):
		var adjusted := maxf(value, 0.05)
		if not is_equal_approx(runoff_threshold, adjusted):
			runoff_threshold = adjusted
			emit_changed()

@export_range(0.25, 4.0, 0.05) var density := 1.0:
	set(value):
		var adjusted := clampf(value, 0.25, 4.0)
		if not is_equal_approx(density, adjusted):
			density = adjusted
			emit_changed()

@export_range(0.25, 4.0, 0.05) var length := 1.0:
	set(value):
		var adjusted := clampf(value, 0.25, 4.0)
		if not is_equal_approx(length, adjusted):
			length = adjusted
			emit_changed()

@export_range(0.5, 4.0, 0.1) var width_scale := 0.8:
	set(value):
		var adjusted := clampf(value, 0.5, 4.0)
		if not is_equal_approx(width_scale, adjusted):
			width_scale = adjusted
			emit_changed()
