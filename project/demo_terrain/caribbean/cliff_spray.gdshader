shader_type spatial;
render_mode unshaded, cull_disabled, shadows_disabled;
#include "surf.gdshaderinc"

varying float opacity;

void vertex() {
	// UV2 points out to sea. COLOR.r distinguishes drops at one impact.
	vec2 p = VERTEX.xz;
	float phase = surf_phase(p, 0.0) / TAU;
	float impact = floor(phase);
	vec3 seed = vec3(dot(p, vec2(15.7, 37.4)) + impact * 3.17 + COLOR.r * 27.1);
	vec3 rnd = fract(sin(seed * vec3(13.13, 17.73, 29.63)) * 4375.3);
	float age = (fract(phase) * wavelength - rnd.x * 0.085) / (0.22 + 0.17 * rnd.y);
	float t = clamp(age, 0.0, 1.0);
	float strength = cliff_strike(p, impact);
	vec2 side = vec2(-UV2.y, UV2.x);
	VERTEX.xz += UV2 * (0.025 + t * (0.12 + 0.24 * rnd.x)) + side * (0.12 + 0.36 * t) * (rnd.z - 0.5);
	VERTEX.y += wave_height * strength * (1.3 + 5.2 * rnd.y) * 4.0 * t * (1.0 - t);
	float radius = (0.006 + 0.013 * rnd.x) * (1.0 - 0.65 * t);
	vec4 center = MODELVIEW_MATRIX * vec4(VERTEX, 1.0);
	center.xy += (UV - 0.5) * 2.0 * radius * vec2(1.0, 1.3);
	POSITION = PROJECTION_MATRIX * center;
	opacity = strength * smoothstep(0.0, 0.04, wave_height) * smoothstep(0.0, 0.05, t) * (1.0 - smoothstep(0.58, 1.0, t));
}

void fragment() {
	ALBEDO = vec3(0.93, 1.0, 1.0);
	ALPHA = clamp(foam_intensity * opacity * (1.0 - smoothstep(0.15, 0.5, length(UV - 0.5))), 0.0, 1.0);
}
