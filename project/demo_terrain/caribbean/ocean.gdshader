shader_type spatial;
render_mode unshaded;

uniform vec3 shallows : source_color = vec3(0.65, 0.94, 0.84);
uniform vec3 lagoon : source_color = vec3(0.035, 0.78, 0.80);
uniform vec3 offshore : source_color = vec3(0.035, 0.29, 0.60);

uniform bool seabed = true;
#include "surf.gdshaderinc"
uniform vec2 wave_direction = vec2(0.0, -1.0);
uniform vec3 to_sun;
varying vec2 position_xz;
varying vec3 swell_normal;

vec3 swells(vec2 p, float travel) {
	vec2 d = wave_direction;
	vec2 side = vec2(-d.y, d.x);
	float k = TAU / wavelength;
	float main = k * (dot(p, d) - travel);
	float cross_wave = k * (dot(p, d * 1.27 + side * 0.71) - 1.21 * travel);
	float long_wave = k * (dot(p, d * 0.62 - side * 0.29) - 0.83 * travel);
	// Height and its two partial derivatives share the same phases.
	vec3 weights = vec3(0.58, 0.26, 0.32);
	vec3 phases = vec3(main, cross_wave, long_wave);
	vec3 slopes = k * weights * cos(phases);
	vec2 gradient = slopes.x * d + slopes.y * (d * 1.27 + side * 0.71)
			+ slopes.z * (d * 0.62 - side * 0.29);
	return vec3(dot(weights, sin(phases)), gradient);
}

void vertex() {
	position_xz = VERTEX.xz;
	swell_normal = vec3(0.0, 1.0, 0.0);
	if (effects) {
		float fade = smoothstep(0.0, 0.76, UV.y);
		vec3 wave = wave_height * fade * swells(position_xz, wave_time * wave_speed);
		// Compress the incoming swell into a shallower, steeper crest.
		float front = cos(surf_phase(position_xz, UV.y));
		float breaker = 0.44 * wave_height * smoothstep(0.0, 0.22, UV.y) * (1.0 - fade);
		VERTEX.y += wave.x + breaker * (front + 0.28 * (2.0 * front * front - 1.0));
		swell_normal = normalize(MODEL_NORMAL_MATRIX * vec3(-wave.y, 1.0, -wave.z));
	}
}

float hash(vec2 p) {
	vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}

float field(vec2 p) {
	vec2 cell = floor(p);
	vec2 f = smoothstep(vec2(0.0), vec2(1.0), fract(p));
	return mix(mix(hash(cell), hash(cell + vec2(1, 0)), f.x),
			mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1)), f.x), f.y);
}

vec3 bottom_color(vec3 water, vec2 p, float depth, vec2 cover) {
	float shoals = field(p * 1.8);
	float grain = field(p * 12.0);
	float detail = field(p * 34.0);
	float ripples = sin(54.0 * p.y + 13.0 * shoals + 4.0 * field(p * 4.0));
	float sand = (0.027 * ripples + 0.23 * (shoals - 0.5)) * (1.0 - smoothstep(0.12, 0.5, depth));
	water *= 1.0 + sand;

	// Fine ripples follow the pale sand crests. Broken reef heads shade
	// the raised outer shelf, with water visible through the gaps.
	float bank = cover.y * (1.0 - smoothstep(0.28, 0.63, depth));
	water = mix(water, vec3(0.36, 0.89, 0.73) * (1.0 + 0.06 * ripples), 0.68 * bank);
	float shelf = smoothstep(0.13, 0.29, depth) * (1.0 - smoothstep(0.55, 1.0, depth));
	float heads = smoothstep(0.26, 0.72, 0.55 * grain + 0.25 * detail + 0.2 * shoals);
	float reef = smoothstep(0.08, 0.80, cover.x + 0.32 * (heads - 0.5));
	vec3 coral = mix(vec3(0.005, 0.10, 0.14), vec3(0.09, 0.39, 0.26), detail * heads);
	water = mix(water, coral, reef * (0.60 + 0.36 * heads) * shelf);
	float rock = smoothstep(0.73, 0.84, field(p * 7.0) + 0.12 * (detail - 0.5));
	float clusters = smoothstep(0.55, 0.85, field(p * 2.5 + 13.0));
	vec3 stone = vec3(0.014, 0.14, 0.20) * (0.7 + 0.8 * grain);
	return mix(water, stone, rock * clusters * shelf * 0.65);
}

vec3 surface_color(vec3 water, vec2 p, float depth, float distance_to_shore, float rock, vec3 eye) {
	float t = wave_time * wave_speed * 2.0;
	float swell = field(p * 2.4 + vec2(0.06, 0.17) * t);
	float chop = field(p * vec2(5.0, 17.0) + vec2(-0.4, 0.8) * t + swell * 2.0);
	// Fine ripples break the reflected sky into glints on the swell faces.
	vec2 flow = p + vec2(0.13 * swell, 0.052 * chop);
	vec2 fine = mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * flow;
	vec2 ripple = vec2(field(fine * 29.0 - vec2(0.34, 0.92) * t),
			field(flow * vec2(13.0, 37.0) + vec2(0.4, 1.53) * t)) - 0.5;
	float cliff = rock * (1.0 - smoothstep(0.06, 0.48, distance_to_shore)) * smoothstep(0.0, 0.035, wave_height);
	float impact = cliff_impact(p);
	if (cliff > 0.0) {
		// Backwash moves offshore against the incoming waves.
		float backwash = sin(37.0 * distance_to_shore - t * 5.0 + 5.0 * chop);
		ripple += cliff * (0.65 + impact) * vec2(backwash, 2.0 * chop - 1.0);
		water = mix(water, vec3(0.016, 0.25, 0.26), cliff * 0.76);
	}
	vec3 n = normalize(swell_normal + vec3(ripple.x, 0.0, ripple.y) * 0.23);
	float facing = clamp(dot(n, eye), 0.0, 1.0);
	float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
	vec3 reflected = reflect(-eye, n);
	vec3 sky = mix(vec3(0.86, 0.96, 1.0), vec3(0.14, 0.48, 0.83), smoothstep(0.0, 0.85, reflected.y));
	float light = dot(n, to_sun);
	water *= clamp(1.0 + 1.45 * (light - to_sun.y), 0.52, 1.48);
	water = mix(water, sky, fresnel);
	float spec = max(dot(n, normalize(to_sun + eye)), 0.0);
	water += vec3(1.0, 0.93, 0.79) * (0.13 * pow(spec, 32.0) + 1.05 * pow(spec, 205.0));

	// Refracted light fades as the bottom drops away.
	vec2 warp = vec2(swell, field(p * 3.1 - vec2(0.13, 0.06) * t));
	vec2 q = p * 19.0 + 5.2 * warp + 0.55 * sin(p.yx * 12.0 + t);
	vec2 bend = sin(q.yx + vec2(0.62, -0.81) * t + 1.4 * sin(q + 0.44 * t));
	float caustic = 1.0 - smoothstep(0.0, 0.33, abs(bend.x + bend.y * 0.83));
	water += vec3(0.042, 0.066, 0.054) * caustic * (1.0 - smoothstep(0.09, 0.58, depth));

	if (distance_to_shore < 0.86) {
		float phase = surf_phase(p, distance_to_shore);
		float lace = field(p * 23.0 + vec2(0.0, t * 1.8) + chop * 1.5);
		float curl = phase + 0.74 * (chop - 0.5) + 0.52 * (lace - 0.5);
		float lip = smoothstep(0.84, 0.985, cos(curl));
		float trail = smoothstep(0.16, 0.86, cos(curl - 0.62)) * smoothstep(0.38, 0.78, lace);
		float breaks = smoothstep(0.30, 0.59, 0.68 * swell + 0.32 * chop);
		float zone = smoothstep(0.0, 0.10, distance_to_shore) * (1.0 - smoothstep(0.32, 0.86, distance_to_shore));
		float surf = zone * breaks * max(lip, trail) * smoothstep(0.0, 0.04, wave_height);
		float wash = swash_foam(p, distance_to_shore + swash_reach(p));
		float churn = 0.45 * lace + 0.35 * chop + 0.20 * swell;
		float reach = 0.09 + 0.17 * impact + 0.15 * churn;
		float froth = 1.0 - smoothstep(reach * 0.4, reach, distance_to_shore);
		float foam = froth * (0.38 + 0.62 * smoothstep(0.28, 0.62, churn));
		foam += 0.60 * smoothstep(0.56, 0.77, churn) * (1.0 - froth);
		wash = mix(wash, foam_intensity * foam, cliff);
		water = mix(water, vec3(0.94, 1.0, 0.99), clamp(max(wash, surf * foam_intensity), 0.0, 1.0));
	}
	return water;
}

void fragment() {
	// Depth is measured from the submerged beach profile in terrain units.
	float depth = seabed ? UV2.y : UV.x;
	vec3 water = mix(shallows, lagoon, smoothstep(0.0, 0.25, depth));
	water = mix(water, offshore, smoothstep(0.19, 0.94, depth));
	if (seabed) {
		water = bottom_color(water, position_xz, depth, COLOR.rg);
	}
	if (effects) {
		water = surface_color(water, position_xz, depth, UV.y, UV2.x, mat3(INV_VIEW_MATRIX) * VIEW);
	}
	ALBEDO = water;
}
