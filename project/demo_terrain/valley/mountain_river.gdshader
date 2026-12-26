shader_type spatial;
render_mode cull_disabled, ambient_light_disabled, specular_disabled;

uniform sampler2D ripples : repeat_enable, filter_linear;
uniform sampler2D land_cover : repeat_disable, filter_linear;
uniform vec3 deep : source_color = vec3(0.08, 0.34, 0.40);
uniform vec3 shallow : source_color = vec3(0.28, 0.60, 0.59);
uniform float diameter = 1.0;

void fragment() {
	// Native RiverMesh UVs hold the channel's local XZ coordinates.
	vec2 p = UV / diameter;
	float bank = texture(land_cover, (p + vec2(0.0, 1.0)) * 0.1).r;
	float current = texture(ripples, p * vec2(0.54, 1.3)).r;
	float glint = texture(ripples, p * vec2(1.7, 5.2) + current * 0.17).r;
	float light = smoothstep(0.68, 0.88, glint) * smoothstep(0.4, 0.73, current);
	float shallows = smoothstep(0.15, 1.0, 0.33 * current + 0.72 * bank);
	ALBEDO = mix(deep, shallow, 0.19 + 0.75 * shallows);
	// Sky reflection keeps the shaded water blue beneath the bridge.
	EMISSION = ALBEDO * vec3(0.42, 0.49, 0.58);
	ALBEDO += vec3(0.58, 0.83, 0.92) * light;
}

void light() {
	if (LIGHT_IS_DIRECTIONAL) {
		DIFFUSE_LIGHT += vec3(0.58, 0.51, 0.42) * ATTENUATION;
	}
}
