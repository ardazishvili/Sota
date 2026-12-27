// Fractional cube coordinates on the Caribbean demo's six-ring unit grid.
vec3 water_cell(vec2 p) {
	float r = p.y / 0.75 - 6.0;
	float q = p.x / 0.8660254 - 6.0 - 0.5 * r;
	return vec3(q, r, -q - r);
}

float water_ring(vec3 cell) {
	return max(max(abs(cell.x), abs(cell.y)), abs(cell.z));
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
