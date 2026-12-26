vec3 swells(vec2 p, float travel) {
	vec2 d = wave_direction;
	vec2 side = vec2(-d.y, d.x);
	float k = TAU / wavelength;
	float main = k * (dot(p, d) - travel);
	float cross_wave = k * (dot(p, d * 1.27 + side * 0.71) - 1.21 * travel);
	float long_wave = k * (dot(p, d * 0.62 - side * 0.29) - 0.83 * travel);
	// Height and its two partial derivatives share the same phases.
	vec3 weights = vec3(0.58, 0.26, 0.32);
	vec3 phases = vec3(main, cross_wave, long_wave) + wave_phase;
	vec3 slopes = k * weights * cos(phases);
	vec2 gradient = slopes.x * d + slopes.y * (d * 1.27 + side * 0.71)
			+ slopes.z * (d * 0.62 - side * 0.29);
	return vec3(dot(weights, sin(phases)), gradient);
}
