shader_type spatial;
render_mode unshaded;

uniform vec3 shallows : source_color = vec3(0.65, 0.94, 0.84);
uniform vec3 lagoon : source_color = vec3(0.035, 0.78, 0.80);
uniform vec3 offshore : source_color = vec3(0.035, 0.29, 0.60);

uniform bool seabed = true;
uniform bool effects = true;
uniform float wave_time = 0.0;
uniform float wave_height = 0.065;
uniform float wavelength = 1.45;
uniform float wave_speed = 0.55;
uniform vec2 wave_direction = vec2(0.0, -1.0);
varying vec2 position_xz;

float swells(vec2 p, float travel) {
	vec2 d = wave_direction;
	vec2 side = vec2(-d.y, d.x);
	float k = TAU / wavelength;
	float main = k * (dot(p, d) - travel);
	float cross_wave = k * (dot(p, d * 1.27 + side * 0.71) - 1.21 * travel);
	float long_wave = k * (dot(p, d * 0.62 - side * 0.29) - 0.83 * travel);
	return 0.58 * sin(main) + 0.26 * sin(cross_wave) + 0.32 * sin(long_wave);
}

void vertex() {
	position_xz = VERTEX.xz;
	if (effects) {
		float fade = smoothstep(0.0, 0.76, UV.y);
		VERTEX.y += wave_height * fade * swells(position_xz, wave_time * wave_speed);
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

vec3 bottom_color(vec3 water, vec2 p, float depth) {
	float shoals = field(p * 1.8);
	float grain = field(p * 12.0);
	float detail = field(p * 34.0);
	float ripples = sin(54.0 * p.y + 13.0 * shoals + 4.0 * field(p * 4.0));
	float sand = (0.027 * ripples + 0.23 * (shoals - 0.5)) * (1.0 - smoothstep(0.12, 0.5, depth));
	water *= 1.0 + sand;

	// Group small coral heads into irregular patches on the shelf.
	float shelf = smoothstep(0.13, 0.29, depth) * (1.0 - smoothstep(0.47, 0.80, depth));
	float reef = smoothstep(0.55, 0.82, shoals * 0.72 + grain * 0.21 + detail * 0.07);
	vec3 coral = mix(vec3(0.006, 0.17, 0.21), vec3(0.065, 0.35, 0.28), detail * detail);
	water = mix(water, coral, shelf * reef * 0.60);

	float rock = smoothstep(0.73, 0.84, field(p * 7.0) + 0.12 * (detail - 0.5));
	float clusters = smoothstep(0.55, 0.85, field(p * 2.5 + 13.0));
	vec3 stone = vec3(0.014, 0.14, 0.20) * (0.7 + 0.8 * grain);
	return mix(water, stone, rock * clusters * shelf * 0.65);
}

vec3 surface_color(vec3 water, vec2 p, float depth, float distance_to_shore) {
	float t = wave_time * wave_speed * 2.0;
	float swell = field(p * 2.4 + vec2(0.06, 0.17) * t);
	float chop = field(p * vec2(5.0, 17.0) + vec2(-0.4, 0.8) * t + swell * 2.0);
	float wave = sin(32.0 * p.y + 3.0 * p.x + 1.65 * t + 6.0 * swell + 2.0 * chop);
	water *= 1.0 + 0.036 * wave + 0.12 * (chop - 0.5);
	float glint = smoothstep(0.80, 0.98, 0.72 * chop + 0.28 * wave);
	water += vec3(0.15, 0.21, 0.24) * glint;

	// Refracted light fades as the bottom drops away.
	vec2 warp = vec2(swell, field(p * 3.1 - vec2(0.13, 0.06) * t));
	vec2 q = p * 19.0 + 5.2 * warp + 0.55 * sin(p.yx * 12.0 + t);
	vec2 bend = sin(q.yx + vec2(0.62, -0.81) * t + 1.4 * sin(q + 0.44 * t));
	float caustic = 1.0 - smoothstep(0.0, 0.33, abs(bend.x + bend.y * 0.83));
	water += vec3(0.042, 0.066, 0.054) * caustic * (1.0 - smoothstep(0.09, 0.58, depth));

	// The phase moves toward the shoreline. Leave gaps along the crest.
	float wash = distance_to_shore + 0.035 * (chop - 0.5);
	float crest = cos(33.0 * wash + 1.85 * t + 4.0 * swell);
	float foam = smoothstep(0.40, 0.94, crest) * (1.0 - smoothstep(0.05, 0.28, wash));
	float gaps = field(p * 10.0 + vec2(0.0, 0.35 * t));
	foam *= smoothstep(0.22, 0.67, gaps + 0.2 * (chop - 0.5));
	return mix(water, vec3(0.94, 1.0, 0.99), 0.82 * foam);
}

void fragment() {
	// Depth is measured from the submerged beach profile in terrain units.
	float depth = UV.x;
	vec3 water = mix(shallows, lagoon, smoothstep(0.0, 0.25, depth));
	water = mix(water, offshore, smoothstep(0.19, 0.94, depth));
	if (seabed) {
		water = bottom_color(water, position_xz, depth);
	}
	if (effects) {
		water = surface_color(water, position_xz, depth, UV.y);
	}
	ALBEDO = water;
}
