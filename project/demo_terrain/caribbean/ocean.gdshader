shader_type spatial;
render_mode unshaded;

uniform vec3 shallows : source_color = vec3(0.65, 0.94, 0.84);
uniform vec3 lagoon : source_color = vec3(0.035, 0.78, 0.80);
uniform vec3 offshore : source_color = vec3(0.035, 0.29, 0.60);

void fragment() {
	// Depth is measured from the submerged beach profile in terrain units.
	float depth = UV.x;
	vec3 water = mix(shallows, lagoon, smoothstep(0.0, 0.25, depth));
	water = mix(water, offshore, smoothstep(0.19, 0.94, depth));
	ALBEDO = water;
}
