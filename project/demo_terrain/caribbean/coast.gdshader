shader_type spatial;

uniform vec3 sand : source_color = vec3(0.99, 0.88, 0.65);
uniform vec3 grass : source_color = vec3(0.54, 0.75, 0.32);
uniform vec3 hill : source_color = vec3(0.15, 0.49, 0.28);
varying vec3 ground_color;

void vertex() {
	// Distance and width share terrain units across neighboring tiles.
	float cover = smoothstep(UV.y - 0.08, UV.y + 0.12, UV.x);
	float relief = smoothstep(0.07, 0.55, VERTEX.y);
	vec3 wet = mix(sand * vec3(0.61, 0.58, 0.54), sand, smoothstep(0.01, 0.15, UV.x));
	ground_color = mix(wet, mix(grass, hill, relief), cover);
}

void fragment() {
	ALBEDO = ground_color;
	ROUGHNESS = 0.92;
}
