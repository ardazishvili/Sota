shader_type spatial;

uniform sampler2D water_texture : source_color;
uniform sampler2D plain_texture : source_color;
uniform sampler2D mountain_texture : source_color;
uniform sampler2D ground_texture : source_color, repeat_enable, filter_linear_mipmap_anisotropic;
uniform vec2 ground_texture_scale = vec2(1.0);
uniform vec4 ground_texture_tint : source_color = vec4(1.0);
uniform float ground_texture_mipmap_bias = 0.0;
uniform float ground_palette_blend = 0.0;
uniform bool use_ground_texture = false;
uniform vec4 land_cover_color : source_color = vec4(0.55, 0.65, 0.43, 1.0);
uniform vec4 snow_color : source_color = vec4(0.9, 0.96, 1.0, 1.0);
uniform bool snow_covered = false;
uniform sampler2D snow_patch_texture : repeat_enable, filter_linear_mipmap;
uniform bool use_snow_patches = false;
// -1 uses elevation, 0 forces land, and 1 forces water.
uniform int water_override = -1;

uniform sampler2DArray land_blend_textures : source_color, repeat_enable, filter_linear_mipmap_anisotropic;
uniform vec4 land_blend_settings[10]; // Texture scale, mipmap bias, and array layer.
uniform vec4 land_blend_colors[10]; // Linear tint and palette blend.
uniform vec4 land_blend_neighbors[6]; // Tile center in xy and land cover in w.
uniform vec2 land_blend_center;
uniform float land_blend_inner_radius = 0.0;
uniform float land_blend_outer_radius = 0.0;
uniform int land_blend_cover = 0;
uniform sampler2D land_snow_texture : repeat_disable, filter_linear;
uniform sampler2D land_cold_desert_proximity : repeat_disable, filter_linear;
uniform vec4 land_snow_bounds;
uniform vec2 ground_warp = vec2(0.0, 1.0); // Displacement amplitude and inverse tile diameter.

varying vec2 terrain_xz;
varying float terrain_elevation;

void vertex() {
	terrain_xz = VERTEX.xz;
	terrain_elevation = VERTEX.y;
}

vec3 apply_palette(vec3 ground, vec4 palette) {
	float tone = smoothstep(0.08, 0.65, dot(ground, vec3(0.2126, 0.7152, 0.0722)));
	return palette.rgb * mix(ground, vec3(mix(0.78, 1.18, tone)), palette.a);
}

// Use grid coordinates so the distortion meets across adjacent tile meshes.
vec2 warp_ground(vec2 position) {
	vec2 p = position * ground_warp.y;
	vec2 broad = sin(vec2(dot(p, vec2(1.63, 0.91)), dot(p, vec2(-0.74, 1.28))));
	vec2 detail = sin(vec2(dot(p, vec2(-3.1, 2.4)), dot(p, vec2(2.7, 3.4))) + broad.yx);
	return position + ground_warp.x * (0.50 * broad + 0.20 * detail);
}

vec3 sample_land_cover(int cover, float fallback_detail, vec2 position, vec4 gradients) {
	vec4 settings = land_blend_settings[cover];
	vec4 palette = land_blend_colors[cover];
	if (settings.w < 0.0) {
		return palette.rgb * mix(0.82, 1.12, fallback_detail);
	}
	vec2 gradient_scale = settings.xy * exp2(settings.z);
	vec3 ground = textureGrad(land_blend_textures, vec3(position * settings.xy, settings.w),
			gradients.xy * gradient_scale, gradients.zw * gradient_scale).rgb;
	return apply_palette(ground, palette);
}

float land_weight(vec2 position, vec2 center) {
	return 1.0 - smoothstep(land_blend_inner_radius, land_blend_outer_radius, distance(position, center));
}

const int TUNDRA_LAND_COVER = 2;

vec4 blend_land_covers(float fallback_detail, vec2 position, vec4 gradients) {
	vec3 own_ground = sample_land_cover(land_blend_cover, fallback_detail, position, gradients);
	float own_tundra = land_blend_cover == TUNDRA_LAND_COVER ? 1.0 : 0.0;
	float total_weight = land_weight(position, land_blend_center);
	vec4 blended_ground = vec4(own_ground, own_tundra) * total_weight;
	for (int edge = 0; edge < 6; edge++) {
		vec4 neighbor = land_blend_neighbors[edge];
		float weight = land_weight(position, neighbor.xy);
		if (neighbor.w >= 0.0 && weight > 0.0) {
			int cover = int(neighbor.w);
			vec3 ground = cover == land_blend_cover ? own_ground : sample_land_cover(cover, fallback_detail, position, gradients);
			float tundra = cover == TUNDRA_LAND_COVER ? 1.0 : 0.0;
			blended_ground += vec4(ground, tundra) * weight;
			total_weight += weight;
		}
	}
	return total_weight > 0.00001 ? blended_ground / total_weight : vec4(own_ground, own_tundra);
}

float snow_opacity(float detail) {
	float elevation = smoothstep(0.0, 0.4, terrain_elevation);
	return mix(mix(0.17, 0.35, detail), 1.0, elevation);
}

void fragment() {
	vec2 ground_position = warp_ground(terrain_xz);
	vec4 gradients = vec4(dFdx(ground_position), dFdy(ground_position));
	vec3 world_vertex = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	bool water = water_override == -1 ? world_vertex.y < 0.0 : water_override == 1;
	float tundra_coverage = 1.0;
	if (water) {
		ALBEDO = texture(water_texture, UV).rgb;
	} else if (land_blend_outer_radius > 0.0) {
		float detail = texture(plain_texture, ground_position).g;
		vec4 ground = blend_land_covers(detail, ground_position, gradients);
		tundra_coverage = ground.a;
		vec2 snow_uv = (ground_position - land_snow_bounds.xy) / land_snow_bounds.zw;
		float snow = texture(land_snow_texture, snow_uv).r;
		ALBEDO = mix(ground.rgb, snow_color.rgb, smoothstep(0.43, 0.57, snow) * snow_opacity(detail));
	} else if (use_ground_texture) {
		vec3 ground = texture(ground_texture, ground_position * ground_texture_scale, ground_texture_mipmap_bias).rgb;
		ground = apply_palette(ground, vec4(ground_texture_tint.rgb, ground_palette_blend));
		float detail = texture(plain_texture, UV).g;
		ALBEDO = snow_covered ? mix(ground, snow_color.rgb, snow_opacity(detail)) : ground;
	} else {
		float detail = texture(plain_texture, UV).g;
		vec3 ground = land_cover_color.rgb * mix(0.82, 1.12, detail);
		ALBEDO = snow_covered ? mix(ground, snow_color.rgb, snow_opacity(detail)) : ground;
	}
	if (!water && use_snow_patches && tundra_coverage > 0.0) {
		vec2 proximity_uv = (ground_position - land_snow_bounds.xy) / land_snow_bounds.zw;
		float cold_proximity = land_blend_outer_radius > 0.0
				? texture(land_cold_desert_proximity, proximity_uv).r : 0.0;
		// Keep the mask coordinates uniform across tile borders to avoid stretched patches.
		float patch = texture(snow_patch_texture, ground_position * 0.45).r;
		float patch_threshold = mix(0.72, 0.40, cold_proximity);
		float patch_edge = mix(0.82, 0.50, cold_proximity);
		float patch_strength = mix(0.60, 1.0, cold_proximity);
		ALBEDO = mix(ALBEDO, snow_color.rgb,
				smoothstep(patch_threshold, patch_edge, patch) * patch_strength * tundra_coverage);
	}
}
