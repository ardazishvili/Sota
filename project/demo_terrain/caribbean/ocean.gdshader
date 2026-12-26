shader_type spatial;
render_mode unshaded;

uniform vec3 shallows : source_color = vec3(0.65, 0.94, 0.84);
uniform vec3 lagoon : source_color = vec3(0.035, 0.78, 0.80);
uniform vec3 offshore : source_color = vec3(0.035, 0.29, 0.60);

uniform bool seabed = true;
varying vec2 position_xz;

void vertex() {
	position_xz = VERTEX.xz;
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

void fragment() {
	// Depth is measured from the submerged beach profile in terrain units.
	float depth = UV.x;
	vec3 water = mix(shallows, lagoon, smoothstep(0.0, 0.25, depth));
	water = mix(water, offshore, smoothstep(0.19, 0.94, depth));
	ALBEDO = seabed ? bottom_color(water, position_xz, depth) : water;
}
