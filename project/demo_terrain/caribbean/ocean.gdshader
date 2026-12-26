shader_type spatial;
render_mode unshaded;

uniform vec3 shallows : source_color = vec3(0.63, 0.94, 0.83);
uniform vec3 lagoon : source_color = vec3(0.027, 0.76, 0.77);
uniform vec3 offshore : source_color = vec3(0.028, 0.32, 0.57);

uniform bool seabed = true;
uniform sampler2D scene_color : hint_screen_texture, repeat_disable, filter_linear;
uniform sampler2D scene_depth : hint_depth_texture, repeat_disable, filter_nearest;
#include "surf.gdshaderinc"
uniform vec3 to_sun;
varying vec2 position_xz;
varying vec3 swell_normal;
varying float column_height;
varying float exposure;

#include "swells.gdshaderinc"

// The mooring stays fixed while the hull follows the water vertically.
uniform vec2 mooring;
uniform vec2 bow;
uniform bool has_landing = false;
uniform vec4 landing; // Waterline center and landward direction.

void vertex() {
	float level = VERTEX.y;
	position_xz = VERTEX.xz;
	exposure = beach_exposure(position_xz) * (1.0 + 0.23 * smoothstep(0.9, 2.7, UV.y));
	swell_normal = vec3(0.0, 1.0, 0.0);
	if (effects) {
		float fade = smoothstep(0.0, 0.76, UV.y);
		vec3 wave = wave_height * exposure * fade * swells(position_xz, wave_time * wave_speed);
		// Compress the incoming swell into a shallower, steeper crest.
		float front = cos(surf_phase(position_xz, UV.y));
		float breaker = 0.44 * wave_height * exposure * smoothstep(0.0, 0.22, UV.y) * (1.0 - fade);
		float rise = wave.x + breaker * (front + 0.28 * (2.0 * front * front - 1.0));
		VERTEX.y += seabed ? max(rise, -0.85 * UV2.y) : rise;
		swell_normal = normalize(MODEL_NORMAL_MATRIX * vec3(-wave.y, 1.0, -wave.z));
	}
	column_height = (UV2.y + VERTEX.y - level) * length(MODEL_MATRIX[1].xyz);
}

#include "water_field.gdshaderinc"

// A refracted sample must be on screen and behind the water surface.
// Keep the original depth tint where the screen has no submerged geometry.
vec3 transmitted(vec3 tint, vec3 ray, vec3 surface, mat4 projection, mat4 inverse_projection, float travel) {
	// Taper screen-space refraction near the hull so a ray aimed at
	// the seabed cannot pick up the above-water paint instead.
	float refraction = smoothstep(0.35, 0.78, distance(position_xz, mooring));
	if (has_landing) {
		refraction *= smoothstep(0.39, 0.74, distance(position_xz, landing.xy));
	}
	vec4 projected = projection * vec4(surface + ray * travel * refraction, 1.0);
	vec2 uv = projected.xy / projected.w * 0.5 + 0.5;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return tint;
	}
	float z = textureLod(scene_depth, uv, 0.0).r;
	vec4 hit = inverse_projection * vec4(uv * 2.0 - 1.0, z, 1.0);
	float thickness = surface.z - hit.z / hit.w;
	if (z <= 0.0 || thickness <= 0.0) {
		return tint;
	}
	vec3 bed = textureLod(scene_color, uv, 0.0).rgb;
	vec3 transmission = exp(-vec3(7.5, 3.6, 2.8) * travel);
	// Taper at the cut map edge and the short submerged bank strip.
	float rim = smoothstep(5.1, 6.1, water_ring(water_cell(position_xz)));
	float visibility = (1.0 - rim) * smoothstep(0.025, 0.085, column_height);
	return mix(tint, bed * vec3(0.64, 1.0, 1.0), transmission * 0.83 * visibility);
}

void fragment() {
	// Depth is measured from the submerged beach profile in terrain units.
	float depth = seabed ? UV2.y : UV.x;
	vec3 water = mix(shallows, lagoon, smoothstep(0.0, 0.25, depth));
	water = mix(water, offshore, smoothstep(0.19, 0.94, depth));
	vec3 eye = PROJECTION_MATRIX[3][3] > 0.5 ? INV_VIEW_MATRIX[2].xyz : mat3(INV_VIEW_MATRIX) * VIEW;
	vec2 p = position_xz;
	float distance_to_shore = UV.y;
	float rock = UV2.x;
	float t = wave_time * wave_speed * 2.0;
	vec3 n = vec3(0.0, 1.0, 0.0);
	float swell = 0.0;
	float chop = 0.0;
	float impact = 0.0;
	float cliff = rock * (1.0 - smoothstep(0.06, 0.48, distance_to_shore)) * smoothstep(0.0, 0.035, wave_height);
	if (effects) {
		// Advect the ripple pattern along the incoming current. Cross-flow
		// bends the highlights around the headland without stretching over time.
		vec2 side = vec2(-wave_direction.y, wave_direction.x);
		vec2 local = vec2(dot(p, side), -dot(p, wave_direction));
		vec2 drift = local + vec2(0.033, 0.135) * t;
		swell = field(drift * 2.4 + wave_phase.yz);
		chop = field(drift * vec2(5.0, 17.0) + swell * 2.0);
		vec2 flow = drift + vec2(0.13 * swell, 0.052 * chop);
		vec2 fine = mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * flow;
		vec2 ripple = vec2(field(fine * 29.0 - vec2(0.34, 0.92) * t),
				field(flow * vec2(13.0, 37.0))) - 0.5;
		ripple = exposure * (side * ripple.x - wave_direction * ripple.y);
		if (cliff > 0.0) {
			impact = cliff_impact(p);
			// Backwash moves offshore against the incoming waves.
			float backwash = sin(37.0 * distance_to_shore - t * 5.0 + 5.0 * chop);
			ripple += cliff * (0.65 + impact) * vec2(backwash, 2.0 * chop - 1.0);
			water = mix(water, vec3(0.016, 0.25, 0.26), cliff * 0.76);
		}
		n = normalize(swell_normal + vec3(ripple.x, 0.0, ripple.y) * 0.20);
	}
	if (seabed) {
		vec3 ray = refract(-eye, n, 1.0 / 1.333);
		float travel = column_height / max(0.28, -ray.y);
		water = transmitted(water, mat3(VIEW_MATRIX) * ray, VERTEX, PROJECTION_MATRIX, INV_PROJECTION_MATRIX, travel);
	}
	if (effects) {
		float facing = clamp(dot(n, eye), 0.0, 1.0);
		float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
		vec3 reflected = reflect(-eye, n);
		vec3 sky = mix(vec3(0.86, 0.96, 1.0), vec3(0.14, 0.48, 0.83), smoothstep(0.0, 0.85, reflected.y));
		float light = dot(n, to_sun);
		water *= clamp(1.0 + 1.22 * (light - to_sun.y), 0.52, 1.48);
		water = mix(water, sky, fresnel);
		float spec = max(dot(n, normalize(to_sun + mat3(INV_VIEW_MATRIX) * VIEW)), 0.0);
		water += vec3(1.0, 0.93, 0.79) * (0.075 * pow(spec, 34.0) + 0.78 * pow(spec, 230.0));

		// Refracted light fades as the bottom drops away.
		vec2 warp = vec2(swell, field(p * 3.1 - vec2(0.13, 0.06) * t));
		vec2 q = p * 19.0 + 5.2 * warp + 0.55 * sin(p.yx * 12.0 + t);
		vec2 bend = sin(q.yx + vec2(0.62, -0.81) * t + 1.4 * sin(q + 0.44 * t));
		float caustic = 1.0 - smoothstep(0.0, 0.33, abs(bend.x + bend.y * 0.83));
		water += vec3(0.032, 0.052, 0.046) * caustic * (1.0 - smoothstep(0.09, 0.58, depth));

		if (distance_to_shore < 0.86) {
			float phase = surf_phase(p, distance_to_shore);
			float lace = field(p * 23.0 + (-wave_direction * t * 1.8) + chop * 1.5);
			float curl = phase + 0.74 * (chop - 0.5) + 0.52 * (lace - 0.5);
			float lip = smoothstep(0.84, 0.985, cos(curl));
			float trail = smoothstep(0.16, 0.86, cos(curl - 0.62)) * smoothstep(0.38, 0.78, lace);
			float breaks = smoothstep(0.30, 0.59, 0.68 * swell + 0.32 * chop);
			float zone = smoothstep(0.0, 0.10, distance_to_shore) * (1.0 - smoothstep(0.32, 0.86, distance_to_shore));
			float surf = exposure * zone * breaks * max(lip, trail) * smoothstep(0.0, 0.04, wave_height);
			float wash = swash_foam(p, distance_to_shore + swash_reach(p));
			float churn = 0.45 * lace + 0.35 * chop + 0.20 * swell;
			float reach = 0.09 + 0.17 * impact + 0.15 * churn;
			float froth = 1.0 - smoothstep(reach * 0.4, reach, distance_to_shore);
			float foam = froth * (0.38 + 0.62 * smoothstep(0.28, 0.62, churn));
			foam += 0.60 * smoothstep(0.56, 0.77, churn) * (1.0 - froth);
			wash = mix(wash, foam_intensity * foam, cliff);
			water = mix(water, vec3(0.94, 1.0, 0.99), clamp(max(wash, surf * foam_intensity), 0.0, 1.0));
		}
	}
	vec2 offset = p - mooring;
	if (dot(offset, offset) < 0.30) {
		vec2 local = vec2(dot(offset, bow), dot(offset, vec2(-bow.y, bow.x)));
		// Narrow toward the bow and leave a softer shadow below the keel.
		float width = 0.085 - 0.037 * smoothstep(0.06, 0.26, local.x);
		float edge = length(vec2(max(abs(local.x) - 0.155, 0.0), local.y)) - width;
		water *= 0.56 + 0.44 * smoothstep(-0.02, 0.095, edge);
		if (effects) {
			float front = edge * 83.0 - t * 3.8 + 0.7 * sin(local.x * 32.0 + t);
			float rings = smoothstep(0.73, 1.0, cos(front)) * smoothstep(-0.01, 0.02, edge)
					* (1.0 - smoothstep(0.02, 0.16, edge));
			water += vec3(0.105, 0.15, 0.13) * (0.32 + 0.68 * field(p * 21.0 + t)) * rings * smoothstep(0.0, 0.06, wave_height);
		}
	}
	if (has_landing) {
		vec2 stern = p - landing.xy;
		float along = clamp(dot(stern, landing.zw), -0.23, 0.0);
		float gap = length(stern - along * landing.zw);
		water *= 0.58 + 0.42 * smoothstep(0.045, 0.15, gap);
	}
	ALBEDO = water;
}
