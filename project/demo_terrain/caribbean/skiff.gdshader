shader_type spatial;
render_mode cull_disabled;
#include "surf.gdshaderinc"
#include "swells.gdshaderinc"

uniform vec2 mooring;
uniform vec2 bow;
uniform float vertical_scale;

void vertex() {
	if (effects) {
		// The hull moves as one rigid body. Project the sea gradient into
		// its own axes and damp pitch and roll over the length of the keel.
		vec3 wave = swells(mooring, wave_time * wave_speed)
				* wave_height * beach_exposure(mooring) * vertical_scale;
		vec2 side = vec2(-bow.y, bow.x);
		vec3 along = normalize(vec3(1.0, 0.65 * dot(wave.yz, bow), 0.0));
		vec3 across = vec3(0.0, 0.72 * dot(wave.yz, side), 1.0);
		vec3 up = normalize(cross(across, along));
		mat3 tilt = mat3(along, up, cross(along, up));
		VERTEX = tilt * VERTEX + vec3(0.0, wave.x, 0.0);
		NORMAL = tilt * NORMAL;
	}
}

void fragment() {
	vec3 paint = pow(COLOR.rgb, vec3(2.2));
	ALBEDO = paint;
	ROUGHNESS = 0.84;
	EMISSION = paint * 0.35;
}
