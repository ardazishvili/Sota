@tool
extends RefCounted

# Ordered by ClimateSettings.LandCover.
const NAMES := [
	"Water", "Cold desert", "Tundra", "Boreal forest", "Desert", "Grassland",
	"Temperate forest", "Hot desert", "Savanna", "Tropical forest",
]
const COLORS := [
	Color("#559cef"), Color("#c8c0aa"), Color("#99abc0"), Color("#559994"),
	Color("#dbaf79"), Color("#b2cb74"), Color("#5aa960"), Color("#dc8963"),
	Color("#d2cf70"), Color("#32b77c"),
]
const SNOW_NAMES := ["Water", "Snow-free land", "Snow"]
const SNOW_COLORS := [COLORS[0], Color("#78898b"), Color("#e6f4ff")]
