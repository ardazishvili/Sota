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
uniform vec4 snow_patch_color : source_color = vec4(0.9, 0.96, 1.0, 1.0);
uniform vec2 mountain_snowline = vec2(0.0);
uniform sampler2D snow_patch_texture : repeat_enable, filter_linear_mipmap;
uniform bool use_snow_patches = false;
uniform bool use_boreal_tundra_patches = false;
uniform bool use_temperate_transition_patches = false;
uniform bool use_hot_transition_patches = false;
uniform int patch_plant_count = 0;
uniform vec4 patch_plants[128]; // Grid position, canopy type, and rotation.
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
uniform sampler2D land_biome_proximity : repeat_disable, filter_linear;
uniform sampler2D land_hot_proximity : repeat_disable, filter_linear;
uniform vec4 land_proximity_bounds;
uniform vec2 ground_warp = vec2(0.0, 1.0); // Displacement amplitude and inverse tile diameter.

uniform bool use_natural_shoreline = false;
uniform bool shoreline_has_profiles = false;
uniform sampler2D shoreline_field : repeat_disable, filter_linear;
uniform vec4 shoreline_bounds;
uniform vec4 shoreline_colors[10];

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

const int COLD_DESERT_LAND_COVER = 1;
const int TUNDRA_LAND_COVER = 2;
const int BOREAL_LAND_COVER = 3;

const int DESERT_LAND_COVER = 4;
const int GRASSLAND_LAND_COVER = 5;
const int TEMPERATE_FOREST_LAND_COVER = 6;

const int HOT_DESERT_LAND_COVER = 7;
const int SAVANNA_LAND_COVER = 8;
const int TROPICAL_FOREST_LAND_COVER = 9;

vec4 patch_cover(int cover) {
	return vec4(cover == BOREAL_LAND_COVER ? 1.0 : 0.0, cover == DESERT_LAND_COVER ? 1.0 : 0.0,
			cover == GRASSLAND_LAND_COVER ? 1.0 : 0.0, cover == TEMPERATE_FOREST_LAND_COVER ? 1.0 : 0.0);
}

vec3 hot_cover(int cover) {
	return vec3(cover == HOT_DESERT_LAND_COVER ? 1.0 : 0.0,
			cover == SAVANNA_LAND_COVER ? 1.0 : 0.0, cover == TROPICAL_FOREST_LAND_COVER ? 1.0 : 0.0);
}

vec4 blend_land_covers(float fallback_detail, vec2 position, vec4 gradients, out vec4 patch_coverage, out vec3 hot_coverage,
		out float cold_desert_coverage) {
	vec3 own_ground = sample_land_cover(land_blend_cover, fallback_detail, position, gradients);
	float own_tundra = land_blend_cover == TUNDRA_LAND_COVER ? 1.0 : 0.0;
	float own_cold_desert = land_blend_cover == COLD_DESERT_LAND_COVER ? 1.0 : 0.0;
	float total_weight = land_weight(position, land_blend_center);
	vec4 own_patch_cover = patch_cover(land_blend_cover);
	vec4 patch_weight = own_patch_cover * total_weight;
	vec3 hot_weight = hot_cover(land_blend_cover) * total_weight;
	float cold_desert_weight = own_cold_desert * total_weight;
	vec4 blended_ground = vec4(own_ground, own_tundra) * total_weight;
	for (int edge = 0; edge < 6; edge++) {
		vec4 neighbor = land_blend_neighbors[edge];
		float weight = land_weight(position, neighbor.xy);
		if (neighbor.w >= 0.0 && weight > 0.0) {
			int cover = int(neighbor.w);
			vec3 ground = cover == land_blend_cover ? own_ground : sample_land_cover(cover, fallback_detail, position, gradients);
			float tundra = cover == TUNDRA_LAND_COVER ? 1.0 : 0.0;
			blended_ground += vec4(ground, tundra) * weight;
			patch_weight += patch_cover(cover) * weight;
			hot_weight += hot_cover(cover) * weight;
			cold_desert_weight += cover == COLD_DESERT_LAND_COVER ? weight : 0.0;
			total_weight += weight;
		}
	}
	patch_coverage = total_weight > 0.00001 ? patch_weight / total_weight : own_patch_cover;
	hot_coverage = total_weight > 0.00001 ? hot_weight / total_weight : hot_cover(land_blend_cover);
	cold_desert_coverage = total_weight > 0.00001 ? cold_desert_weight / total_weight : own_cold_desert;
	return total_weight > 0.00001 ? blended_ground / total_weight : vec4(own_ground, own_tundra);
}

float patch_hash(vec2 cell) {
	return fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453);
}

float patch_noise(vec2 position) {
	vec2 cell = floor(position);
	vec2 blend = fract(position);
	blend = blend * blend * (3.0 - 2.0 * blend);
	return mix(
			mix(patch_hash(cell), patch_hash(cell + vec2(1.0, 0.0)), blend.x),
			mix(patch_hash(cell + vec2(0.0, 1.0)), patch_hash(cell + vec2(1.0)), blend.x),
			blend.y);
}

vec3 temperate_patches(vec3 ground, vec4 coverage, vec2 proximity, float detail,
		vec2 position, vec2 surface_position, vec4 gradients) {
	float gravel = 0.0;
	float dry_grass = 0.0;
	float litter = 0.0;
	float edge_detail = patch_noise(surface_position * ground_warp.y * 19.0) - 0.5;
	for (int i = 0; i < patch_plant_count; i++) {
		vec4 plant = patch_plants[i];
		vec2 offset = (surface_position - plant.xy) * ground_warp.y;
		if (plant.z == 1.0) {
			float distance_to_trunk = length(offset * vec2(0.92, 1.15));
			litter = max(litter, 1.0 - smoothstep(0.12, 0.51, distance_to_trunk + 0.12 * edge_detail));
		} else if (plant.z == 0.0) {
			vec2 direction = vec2(cos(plant.w), sin(plant.w));
			vec2 fan = vec2(dot(offset, direction), dot(offset, vec2(-direction.y, direction.x)));
			float fan_distance = length((fan - vec2(0.17, 0.0)) * vec2(0.9, 2.0));
			gravel = max(gravel, 1.0 - smoothstep(0.04, 0.28, fan_distance + 0.09 * edge_detail));
			dry_grass = max(dry_grass, 1.0 - smoothstep(0.04, 0.23, length(offset) + 0.08 * edge_detail));
		}
	}
	float grass_edge = smoothstep(0.25, 0.90, proximity.y);
	if (proximity.x > 0.0 && proximity.y > 0.0 && coverage.y + coverage.z > 0.0) {
		vec2 p = surface_position * ground_warp.y;
		// Blend across the shared proximity field so patches carry through tile seams.
		float overlap = smoothstep(0.12, 0.57, min(proximity.x, proximity.y));
		float dry_fraction = proximity.x / (proximity.x + proximity.y);
		vec3 desert = sample_land_cover(DESERT_LAND_COVER, detail, position, gradients);
		vec3 grass = sample_land_cover(GRASSLAND_LAND_COVER, detail, position, gradients);
		float dry_ground = smoothstep(0.24, 0.74, dry_fraction);
		ground = mix(ground, mix(grass, desert, dry_ground), 0.85 * overlap);

		// Exposed gravel forms clusters on the grassy side. On the dry side, use
		// smaller straw-colored remnants that fade into the surrounding desert.
		float gravel_clusters = patch_noise(p * 4.1 + vec2(5.1, 1.7));
		float gravel_breakup = patch_noise(p * 13.0 + vec2(4.0, 9.2));
		float gravel_patch = smoothstep(0.49, 0.72, 0.68 * gravel_clusters + 0.32 * gravel_breakup);
		float grass_side = 1.0 - smoothstep(0.45, 0.70, dry_fraction);
		vec3 exposed_gravel = mix(desert, grass, 0.12);
		ground = mix(ground, exposed_gravel, overlap * grass_side * max(0.78 * gravel_patch, 0.34 * gravel));

		float straw_clusters = patch_noise(p * 6.4 + vec2(12.1, 3.8));
		float straw_breakup = patch_noise(p * 17.0);
		float straw_patch = smoothstep(0.53, 0.75, 0.62 * straw_clusters + 0.38 * straw_breakup);
		float desert_side = smoothstep(0.43, 0.66, dry_fraction);
		vec3 straw = mix(desert, grass, 0.34);
		ground = mix(ground, straw, overlap * desert_side * max(0.55 * straw_patch, 0.28 * dry_grass));
	}
	if (coverage.w > 0.0 && grass_edge > 0.0) {
		vec3 forest = sample_land_cover(TEMPERATE_FOREST_LAND_COVER, detail, position, gradients);
		vec3 grass = sample_land_cover(GRASSLAND_LAND_COVER, detail, position, gradients);
		vec3 forest_floor = mix(mix(forest, grass, 0.60), forest * 0.88, litter);
		ground = mix(ground, forest_floor, grass_edge * coverage.w);
	}
	return ground;
}

vec3 hot_patches(vec3 ground, vec3 coverage, vec2 proximity, float detail,
		vec2 position, vec2 surface_position, vec4 gradients) {
	vec2 p = surface_position * ground_warp.y;
	vec3 savanna = sample_land_cover(SAVANNA_LAND_COVER, detail, position, gradients);
	if (proximity.x > 0.0 && proximity.y > 0.0 && coverage.x + coverage.y > 0.0) {
		float overlap = smoothstep(0.12, 0.64, min(proximity.x, proximity.y));
		float dry_fraction = proximity.x / (proximity.x + proximity.y);
		float drift = 0.78 * patch_noise(p * vec2(2.5, 3.8)) + 0.22 * patch_noise(p * 8.0);
		float exposed_sand = smoothstep(0.27, 0.75, dry_fraction + (drift - 0.5) * 1.42 + 0.10);
		vec3 sand = sample_land_cover(HOT_DESERT_LAND_COVER, detail, position, gradients);
		vec3 dry_grass = mix(savanna, sand, 0.24);
		ground = mix(ground, mix(dry_grass, sand, exposed_sand), overlap);
	}
	if (proximity.y > 0.10 && coverage.y + coverage.z > 0.0) {
		float canopy = 0.0;
		float fringe = patch_noise(p * 11.0) - 0.5;
		for (int i = 0; i < patch_plant_count; i++) {
			vec4 plant = patch_plants[i];
			if (plant.z == 2.0) {
				float distance_to_palm = distance(surface_position, plant.xy) * ground_warp.y;
				canopy = max(canopy, 1.0 - smoothstep(0.20, 0.75, distance_to_palm + fringe * 0.16));
			}
		}
		vec3 forest = sample_land_cover(TROPICAL_FOREST_LAND_COVER, detail, position, gradients);
		float forest_edge = smoothstep(0.10, 0.72, proximity.y);
		vec3 understory = mix(forest, savanna, 0.42);
		float opening = (1.0 - canopy) * coverage.z;
		ground = mix(ground, mix(forest, savanna, 0.45), 0.68 * opening * forest_edge);
		ground = mix(ground, understory, 0.64 * canopy * coverage.y * forest_edge);
	}
	return ground;
}

vec3 blend_shoreline(vec3 base, bool water_tile, vec2 ground_position, vec4 gradients) {
	vec2 field_uv = (terrain_xz - shoreline_bounds.xy) / shoreline_bounds.zw;
	ivec2 field_size = textureSize(shoreline_field, 0);
	// Average over a fixed fraction of a tile so corner rounding is independent of raster resolution.
	vec2 smoothing = vec2(0.17 / ground_warp.y) / shoreline_bounds.zw;
	float distance = texture(shoreline_field, field_uv).r * 0.28;
	for (int direction = 0; direction < 8; direction++) {
		float angle = float(direction) * PI / 4.0;
		vec2 offset = vec2(cos(angle), sin(angle)) * smoothing;
		distance += texture(shoreline_field, field_uv + offset).r * 0.09;
	}
	// Decode signed distance in tile diameters, positive in water.
	distance = (distance - 0.5) * 0.60;
	vec2 tile_position = terrain_xz * ground_warp.y;
	float variation = 0.105 * (patch_noise(tile_position * 2.8) - 0.5);
	variation += 0.025 * (patch_noise(tile_position * 8.0) - 0.5);
	distance += variation;

	float reach = 1.0 - smoothstep(0.14, 0.24, abs(distance));
	if (reach <= 0.0) {
		return base;
	}

	ivec2 cell = clamp(ivec2(field_uv * vec2(field_size)), ivec2(0), field_size - ivec2(1));
	int cover = clamp(int(round(texelFetch(shoreline_field, cell, 0).g * 255.0)), 1, 9);
	float detail = texture(plain_texture, ground_position).g;
	vec3 ground = shoreline_has_profiles
			? sample_land_cover(cover, detail, ground_position, gradients)
			: shoreline_colors[cover].rgb * mix(0.82, 1.12, detail);
	vec3 bank = mix(ground * 0.84, vec3(0.64, 0.49, 0.31), 0.34);
	float grit = patch_noise(tile_position * 27.0);
	bank *= mix(0.84, 1.13, grit);

	vec3 water = texture(water_texture, fract(tile_position * 0.55)).rgb;
	vec3 shallow = mix(water, mix(bank, vec3(0.13, 0.28, 0.29), 0.45), 0.68) * 1.15;
	vec3 near_water = mix(shallow, water, smoothstep(0.01, 0.19, distance));
	vec3 near_land = mix(water_tile ? bank : base, bank, smoothstep(-0.15, -0.02, distance));
	float edge = max(fwidth(distance), 0.008);
	vec3 shoreline = mix(near_land, near_water, smoothstep(-edge, edge, distance));
	return mix(base, shoreline, reach);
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
		vec4 patch_coverage;
		vec3 hot_coverage;
		float cold_desert_coverage;
		vec4 ground = blend_land_covers(detail, ground_position, gradients, patch_coverage, hot_coverage,
				cold_desert_coverage);
		tundra_coverage = ground.a;
		vec2 proximity_uv = (ground_position - land_proximity_bounds.xy) / land_proximity_bounds.zw;
		if (use_snow_patches && cold_desert_coverage > 0.0) {
			float tundra_proximity = texture(land_biome_proximity, proximity_uv).g;
			float fringe = smoothstep(0.20, 0.82, tundra_proximity);
			float mask = texture(snow_patch_texture, ground_position * 0.45).r;
			float exposed_ground = 1.0 - smoothstep(0.45, 0.68, mask);
			vec3 tundra_ground = sample_land_cover(TUNDRA_LAND_COVER, detail, ground_position, gradients);
			ground.rgb = mix(ground.rgb, tundra_ground, fringe * exposed_ground * cold_desert_coverage);
		}
		if (use_boreal_tundra_patches && patch_coverage.x > 0.0) {
			float proximity = texture(land_biome_proximity, proximity_uv).g;
			float noise = texture(snow_patch_texture, ground_position * 0.45 + vec2(0.31, 0.57)).r;
			float threshold = mix(0.85, 0.36, proximity);
			float patch = smoothstep(threshold, threshold + 0.09, noise) * smoothstep(0.05, 0.75, proximity);
			vec3 tundra_ground = sample_land_cover(TUNDRA_LAND_COVER, detail, ground_position, gradients);
			ground.rgb = mix(ground.rgb, tundra_ground, patch * patch_coverage.x);
		}
		if (use_temperate_transition_patches) {
			vec2 proximity = texture(land_biome_proximity, proximity_uv).ba;
			ground.rgb = temperate_patches(ground.rgb, patch_coverage, proximity, detail, ground_position, terrain_xz, gradients);
		}
		if (use_hot_transition_patches) {
			vec2 proximity = texture(land_hot_proximity, proximity_uv).rg;
			ground.rgb = hot_patches(ground.rgb, hot_coverage, proximity, detail, ground_position, terrain_xz, gradients);
		}
		ALBEDO = ground.rgb;
	} else if (use_ground_texture) {
		vec3 ground = texture(ground_texture, ground_position * ground_texture_scale, ground_texture_mipmap_bias).rgb;
		ground = apply_palette(ground, vec4(ground_texture_tint.rgb, ground_palette_blend));
		ALBEDO = ground;
	} else {
		float detail = texture(plain_texture, UV).g;
		vec3 ground = land_cover_color.rgb * mix(0.82, 1.12, detail);
		ALBEDO = ground;
	}
	if (!water && use_snow_patches && tundra_coverage > 0.0) {
		vec2 proximity_uv = (ground_position - land_proximity_bounds.xy) / land_proximity_bounds.zw;
		float cold_proximity = land_blend_outer_radius > 0.0
				? texture(land_biome_proximity, proximity_uv).r : 0.0;
		// Keep the mask coordinates uniform across tile borders to avoid stretched patches.
		float patch = texture(snow_patch_texture, ground_position * 0.45).r;
		float patch_threshold = mix(0.72, 0.40, cold_proximity);
		float patch_edge = mix(0.82, 0.50, cold_proximity);
		float patch_strength = mix(0.82, 1.0, cold_proximity);
		vec3 patch_snow = snow_patch_color.rgb;
		if (land_blend_outer_radius > 0.0 && land_blend_settings[COLD_DESERT_LAND_COVER].w >= 0.0) {
			float detail = texture(plain_texture, ground_position).g;
			patch_snow = sample_land_cover(COLD_DESERT_LAND_COVER, detail, ground_position, gradients);
		}
		ALBEDO = mix(ALBEDO, patch_snow,
				smoothstep(patch_threshold, patch_edge, patch) * patch_strength * tundra_coverage);
	}
	if (!water && mountain_snowline.y > mountain_snowline.x) {
		float transition_height = mountain_snowline.y - mountain_snowline.x;
		float texture_offset = (patch_noise(ground_position * ground_warp.y * 13.0) - 0.5) * 0.20;
		float snow = smoothstep(mountain_snowline.x, mountain_snowline.y,
				terrain_elevation + texture_offset * transition_height);
		ALBEDO = mix(ALBEDO, vec3(1.0), snow);
	}

	if (use_natural_shoreline) {
		ALBEDO = blend_shoreline(ALBEDO, water, ground_position, gradients);
	}

}
