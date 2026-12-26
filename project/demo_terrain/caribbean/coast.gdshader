shader_type spatial;
#include "surf.gdshaderinc"

uniform vec3 sand : source_color = vec3(1.0, 0.93, 0.76);
uniform vec3 grass : source_color = vec3(0.54, 0.75, 0.32);
uniform vec3 hill : source_color = vec3(0.15, 0.49, 0.28);
uniform vec3 limestone : source_color = vec3(0.75, 0.68, 0.55);
uniform vec2 ground_offset = vec2(0.0);
uniform sampler2D ground_noise : repeat_enable, filter_linear_mipmap_anisotropic;
uniform vec3 new_growth : source_color = vec3(0.64, 0.80, 0.33);
uniform vec3 dry_grass : source_color = vec3(0.86, 0.76, 0.45);
uniform vec3 soil : source_color = vec3(0.60, 0.43, 0.24);
varying vec3 terrain;

void vertex() {
	terrain = VERTEX;
}

void fragment() {
	// UV carries distance from the waterline and local beach width.
	float d = UV.x;
	float relief = smoothstep(0.07, 0.55, terrain.y);
	// Sample in terrain space so patches continue across tile boundaries.
	vec2 p = terrain.xz + ground_offset;
	float broad = texture(ground_noise, p * 0.047).r;
	float patches = texture(ground_noise, p * 0.16).r;
	float flecks = texture(ground_noise, p * 0.67).r - 0.5;
	float moisture = mix(broad, patches, 0.32) + 0.22 * flecks + 0.22 * (relief - 0.42);
	vec3 ground = mix(new_growth, grass, smoothstep(0.31, 0.53, moisture));
	ground = mix(ground, hill, smoothstep(0.39, 0.78, moisture));
	ground = mix(ground, dry_grass, 0.84 * (1.0 - smoothstep(0.16, 0.33, moisture)));
	ground *= 1.0 + 0.16 * flecks;
	// Dry openings expose earth inland and windblown sand near the beach.
	vec2 across = mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * p;
	float erosion = texture(ground_noise, across * 0.23 + vec2(0.36, 0.17)).r;
	float grit = texture(ground_noise, across * 2.8).r;
	float bare = smoothstep(0.70, 0.86, erosion + 0.35 * (0.46 - moisture) + 0.16 * (grit - 0.5));
	float coastal = 1.0 - smoothstep(0.12, 1.45, d - UV.y);
	vec3 earth = mix(soil, sand, 0.16 + 0.65 * coastal);
	ground = mix(ground, earth * (0.8 + 0.38 * grit), 0.75 * bare);

	// Small pale outcrops cluster on slopes and around exposed rock.
	vec3 up = normalize(mat3(INV_VIEW_MATRIX) * NORMAL);
	float slope = smoothstep(0.04, 0.32, 1.0 - up.y);
	float ledges = texture(ground_noise, p * 0.38 + vec2(0.1, 0.7)).r;
	float cluster = smoothstep(0.69, 0.89, ledges + slope * 0.23 + 0.12 * UV2.x);
	float chips = smoothstep(0.52, 0.67, grit + 0.24 * flecks);
	float rubble = cluster * (0.23 + 0.62 * chips);
	ground = mix(ground, limestone * (0.67 + 0.54 * grit), rubble);
	// Break up the back of the beach without pushing grass into the wash.
	float fringe = 0.34 * (erosion - 0.5) + 0.31 * flecks + 0.14 * (grit - 0.5);
	float margin = d - UV.y - fringe;
	float cover = smoothstep(-0.035, 0.105, margin) * smoothstep(0.13, 0.26, d);
	float dune = 1.0 - smoothstep(0.05, 0.42, margin);
	vec3 dune_grass = mix(grass, dry_grass, smoothstep(0.34, 0.67, erosion + 0.25 * flecks));
	ground = mix(ground, dune_grass, dune * (1.0 - rubble) * 0.79);
	float dry = smoothstep(0.01, 0.14, d);
	vec3 beach = mix(sand * vec3(0.60, 0.54, 0.46), sand, dry);
	beach = mix(beach, mix(sand, soil, 0.24), dry * smoothstep(-0.16, 0.06, margin));
	// Stretch noise along the bedding. Vary its height and let eroded
	// patches interrupt seams instead of tracing each ledge across the cliff.
	float height = terrain.y + 0.095 * (ledges - 0.5) + 0.035 * flecks;
	vec2 bedding = vec2(across.x * 0.26, height * 2.45 + across.y * 0.09);
	float beds = texture(ground_noise, bedding).r;
	float seam = (1.0 - smoothstep(0.27, 0.46, beds)) * smoothstep(0.25, 0.67, erosion);
	// Vertical runoff and narrow fractures cut through the softer layers.
	vec2 wall = p * 0.96 + vec2(0.14, -0.22) * terrain.y + 0.035 * flecks;
	float runoff = texture(ground_noise, wall).r;
	float cracks = 1.0 - smoothstep(0.012, 0.070, abs(runoff - 0.47));
	float weathering = cracks * smoothstep(0.38, 0.76, patches + 0.34 * flecks);
	vec3 stone = limestone * (0.94 + 0.17 * UV2.y + 0.23 * (beds - 0.5)
			+ 0.29 * (runoff - 0.5) - 0.12 * seam - 0.19 * weathering);
	float damp = 1.0 - smoothstep(0.015, 0.18 + 0.14 * (runoff - 0.5), terrain.y);
	stone *= mix(vec3(1.0), vec3(0.54, 0.60, 0.61), damp);
	float face = 1.0 - smoothstep(0.19, 0.48, d + UV2.y * 0.09);
	float bluff = UV2.x * max(face, slope * (1.0 - smoothstep(0.4, 0.8, d)));
	// Mipmaps filter the small grain as the camera pulls back.
	float grain = texture(ground_noise, p * 7.3).r - 0.5;
	float detail = 0.55 * (grit - 0.5) + 0.45 * grain;
	ground *= 1.0 + 0.44 * detail;
	beach *= 1.0 + 0.17 * detail * dry;
	stone *= 1.0 + 0.16 * detail;
	ALBEDO = mix(mix(beach, ground, cover), stone, bluff);
	float rough = mix(0.83, 0.93, cover) - 0.13 * max(rubble * cover, bluff);
	ROUGHNESS = mix(0.56, clamp(rough + 0.16 * detail, 0.6, 1.0), dry);
	if (effects && d < 0.23 && wave_height > 0.0) {
		// A thin wash retreats over wet sand without moving the terrain.
		float reach = swash_reach(terrain.xz);
		float tip = reach - d;
		float beach_mask = (1.0 - bluff) * (1.0 - cover);
		float film = smoothstep(-0.012, 0.02, tip) * beach_mask;
		ALBEDO = mix(ALBEDO, vec3(0.27, 0.71, 0.61), film * 0.72);
		float foam = swash_foam(terrain.xz, tip) * beach_mask;
		ALBEDO = mix(ALBEDO, vec3(0.94, 1.0, 0.99), min(foam, 1.0));
		ROUGHNESS = mix(ROUGHNESS, 0.26, film);
		if (bluff > 0.0) {
			float impact = cliff_impact(terrain.xz);
			float runup = wave_height * (0.16 + 0.65 * impact + 0.13 * UV2.y);
			float wet = bluff * (1.0 - smoothstep(runup, runup + 0.05, d));
			ALBEDO *= 1.0 - 0.36 * wet;
			float spray = wet * (1.0 - smoothstep(0.0, runup + 0.006, d));
			spray *= (0.42 + 0.45 * impact) * smoothstep(0.0, 0.035, wave_height);
			ALBEDO = mix(ALBEDO, vec3(0.94, 1.0, 0.99), min(1.0, foam_intensity * spray));
			ROUGHNESS = mix(ROUGHNESS, 0.19, wet);
		}
	}
}
