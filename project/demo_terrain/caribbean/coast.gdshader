shader_type spatial;

uniform vec2 water_centers[64];
uniform int water_count;
uniform vec3 sand : source_color = vec3(0.99, 0.88, 0.65);
uniform vec3 grass : source_color = vec3(0.54, 0.75, 0.32);
uniform vec3 hill : source_color = vec3(0.15, 0.49, 0.28);
varying vec3 ground_color;

void vertex() {
	// Tint only the land. Water coverage stays exactly on the native tile edges.
	float nearest = 2.0;
	for (int i = 0; i < water_count; i++) {
		nearest = min(nearest, distance(VERTEX.xz, water_centers[i]));
	}
	float cover = smoothstep(0.88, 1.14, nearest);
	float relief = smoothstep(0.07, 0.55, VERTEX.y);
	ground_color = mix(sand, mix(grass, hill, relief), cover);
}

void fragment() {
	ALBEDO = ground_color;
	ROUGHNESS = 0.92;
}
