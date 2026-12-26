shader_type spatial;
render_mode specular_disabled;

uniform sampler2D rock : source_color, repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D snow_patches : repeat_enable, filter_linear;
uniform float snow_coverage : hint_range(0.0, 1.0) = 0.0;
uniform float mountain_height = 0.48;
uniform vec3 snow : source_color = vec3(0.87, 0.92, 0.97);
uniform sampler2D land_cover : repeat_disable, filter_linear;
uniform float diameter = 1.0;
uniform vec3 grass : source_color = vec3(0.46, 0.61, 0.33);
uniform vec3 meadow : source_color = vec3(0.86, 0.73, 0.41);
uniform vec3 forest : source_color = vec3(0.18, 0.33, 0.23);
varying vec3 ground;

void vertex() {
	ground = VERTEX;
}

void fragment() {
	vec3 normal = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	vec3 weights = pow(abs(normal), vec3(4.0));
	weights /= dot(weights, vec3(1.0));
	vec3 p = ground * vec3(0.58, 0.96, 0.58);
	vec3 stone = texture(rock, p.zy).rgb * weights.x
		+ texture(rock, p.xz).rgb * weights.y
		+ texture(rock, p.xy).rgb * weights.z;
	float detail = dot(stone, vec3(0.3, 0.6, 0.1));
	float slope = 1.0 - normal.y;
	float exposure = smoothstep(0.055, 0.15, ground.y);
	float outcrop = smoothstep(0.08, 0.22, ground.y + exposure * (0.18 * slope + 0.1 * detail));
	vec2 field_uv = (ground.xz / diameter + vec2(0.0, 1.0)) * 0.1;
	vec4 cover_map = texture(land_cover, field_uv);
	float patches = texture(snow_patches, ground.xz * 0.13).r;
	float flecks = texture(snow_patches, ground.xz * 1.65).r - 0.5;
	float gold = smoothstep(0.46, 0.79, patches + 0.16 * flecks + 0.16 * (detail - 0.3));
	vec3 turf = mix(grass, meadow, gold);
	// A strip of fresh grass separates the dry meadow from the gravel.
	turf = mix(turf, grass, 0.66 * smoothstep(0.0, 0.42, cover_map.r));
	turf = mix(turf, forest, smoothstep(0.0, 0.85, cover_map.g));
	vec3 gravel = mix(vec3(0.34, 0.28, 0.19), stone, 0.48);
	turf = mix(turf, gravel, smoothstep(0.24, 0.82, cover_map.r + 0.32 * (detail - 0.3)));
	// Break up the edges of the scree fans with the mountain's rock texture.
	float rubble = smoothstep(0.16, 0.82, cover_map.b + 0.46 * (detail - 0.3));
	turf = mix(turf, mix(gravel, stone, 0.6), 0.76 * rubble);
	// Retain the broad stone planes and soften high-frequency texture on cliffs.
	vec3 cliff = mix(stone, vec3(0.27, 0.245, 0.22), 0.23) * vec3(0.82, 0.92, 1.04);
	vec3 color = mix(turf * (0.81 + 0.70 * detail + 0.12 * flecks), cliff, outcrop);
	float wear = cover_map.a + 0.28 * flecks + 0.22 * (detail - 0.3);
	float track = smoothstep(0.26, 0.74, wear);
	vec3 earth = mix(vec3(0.29, 0.17, 0.078), vec3(0.62, 0.415, 0.205),
			0.53 * smoothstep(0.50, 0.98, wear) + 0.88 * detail);
	color = mix(color, earth, track);
	// Use grid coordinates so snow drifts continue across hex boundaries.
	float elevation = (ground.y - 0.035) / mountain_height;
	float drift = texture(snow_patches, ground.xz * 0.49).r - 0.5;
	float snowline = mix(1.05, 0.36, snow_coverage);
	float shelter = 0.12 * normal.z - 0.35 * slope;
	float accumulation = elevation + shelter + 0.39 * drift + 0.16 * (0.25 - detail);
	float cover = smoothstep(snowline - 0.06, snowline + 0.06, accumulation);
	cover *= smoothstep(0.44, 0.83, normal.y) * smoothstep(0.0, 0.15, snow_coverage);
	ALBEDO = mix(color, snow * (0.94 + 0.12 * drift), cover);
}
