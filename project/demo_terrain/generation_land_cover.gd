@tool
extends "res://demo_terrain/generation_local_moisture.gd"


func get_land_cover_fields() -> Dictionary:
	return get_native_land_cover_fields()


func classify(temperature: float, moisture: float, settings: ClimateSettings) -> int:
	return classify_land_cover(temperature, moisture, settings)
