// Water, sand and spray use terrain coordinates and one clock at the wet edge.
uniform bool effects = true;
uniform vec3 wave_phase = vec3(0.0);
uniform float wave_time = 0.0;
uniform float wave_height = 0.065;
uniform float wavelength = 1.45;
uniform float wave_speed = 0.55;
uniform float foam_intensity = 0.8;

float surf_phase(vec2 p, float distance_to_shore) {
	float bend = 1.32 * sin(p.x * 2.1 + p.y * 1.4 + wave_phase.y) + 0.52 * sin(p.y * 4.3 - p.x * 3.2 + wave_phase.z);
	return TAU * (distance_to_shore / 0.37 + wave_time * wave_speed) / wavelength + bend + wave_phase.x;
}

float swash_reach(vec2 p) {
	float surge = 0.5 + 0.5 * sin(surf_phase(p, 0.0));
	return wave_height * (0.12 + 1.45 * surge * surge);
}

float swash_foam(vec2 p, float distance_to_tip) {
	float froth = sin(57.0 * p.x + 5.0 * sin(p.y * 18.0)) * sin(43.0 * p.y + p.x * 27.0);
	float edge = 1.0 - smoothstep(0.005, 0.033, abs(distance_to_tip + 0.009 * froth));
	return foam_intensity * smoothstep(0.0, 0.032, wave_height) * edge * (0.78 + 0.22 * froth);
}

// A travelling group of larger waves strikes only part of the rock face.
float cliff_strike(vec2 p, float cycle) {
	return smoothstep(-0.15, 0.88, sin(dot(p, vec2(4.5, 2.7)) + cycle * 2.4));
}

float cliff_impact(vec2 p) {
	float phase = surf_phase(p, 0.0) / TAU;
	return cliff_strike(p, floor(phase)) * sin(PI * min(1.0, fract(phase) * 2.8));
}
