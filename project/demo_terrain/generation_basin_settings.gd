@tool
extends Resource

@export_range(0.0, 12.0, 0.05, "or_greater") var marsh_runoff_threshold := 0.35:
	set(value):
		marsh_runoff_threshold = clampf(value, 0.0, lake_runoff_threshold)
		emit_changed()

@export_range(0.0, 12.0, 0.05, "or_greater") var lake_runoff_threshold := 5.0:
	set(value):
		lake_runoff_threshold = maxf(value, marsh_runoff_threshold)
		emit_changed()
