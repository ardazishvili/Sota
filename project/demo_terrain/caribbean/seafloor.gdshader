shader_type spatial;
render_mode unshaded;

uniform vec2 pattern_offset = vec2(0.0);
varying vec3 terrain;

void vertex() {
	terrain = VERTEX;
}

#include "water_field.gdshaderinc"

void fragment() {
	vec2 p = terrain.xz;
	vec2 cover = COLOR.rg;
	float depth = UV2.y;
	// Round the view ray intersection to the nearest hex. Allow for the
	// highest crest so the floor never sticks out below the open map rim.
	vec3 ray = PROJECTION_MATRIX[3][3] > 0.5 ? INV_VIEW_MATRIX[2].xyz : mat3(INV_VIEW_MATRIX) * VIEW;
	vec3 local_ray = inverse(mat3(MODEL_MATRIX)) * ray;
	vec2 waterline = p + local_ray.xz * ((depth + 0.15) / max(local_ray.y, 0.01));
	vec3 cube = water_cell(waterline);
	vec3 cell = round(cube);
	vec3 error = abs(cell - cube);
	if (error.x > max(error.y, error.z)) {
		cell.x = -cell.y - cell.z;
	} else if (error.y > error.z) {
		cell.y = -cell.x - cell.z;
	} else {
		cell.z = -cell.x - cell.y;
	}
	if (water_ring(cell) > 6.0) {
		discard;
	}
	p += pattern_offset;
	float shoals = field(p * 1.8);
	float grain = field(p * 12.0);
	float detail = field(p * 34.0);
	float ripples = sin(54.0 * p.y + 13.0 * shoals + 4.0 * field(p * 4.0));
	float sand = (0.065 * ripples + 0.23 * (shoals - 0.5)) * (1.0 - smoothstep(0.12, 0.5, depth));
	vec3 sand_color = vec3(0.65, 0.82, 0.63) * (1.0 + sand);

	// Fine ripples follow the pale sand crests. Broken reef heads shade
	// the raised outer shelf, with water visible through the gaps.
	float bank = cover.y * (1.0 - smoothstep(0.28, 0.63, depth));
	sand_color = mix(sand_color, vec3(1.0, 0.97, 0.73) * (1.0 + 0.06 * ripples), 0.68 * bank);
	float shelf = smoothstep(0.13, 0.29, depth) * (1.0 - smoothstep(0.55, 1.0, depth));
	float heads = smoothstep(0.26, 0.72, 0.55 * grain + 0.25 * detail + 0.2 * shoals);
	float reef = smoothstep(0.08, 0.80, cover.x + 0.32 * (heads - 0.5));
	vec3 coral = mix(vec3(0.005, 0.065, 0.084), vec3(0.15, 0.43, 0.22), detail * heads);
	sand_color = mix(sand_color, coral, reef * (0.78 + 0.21 * heads) * shelf);
	float rock = smoothstep(0.73, 0.84, field(p * 7.0) + 0.12 * (detail - 0.5));
	float clusters = smoothstep(0.55, 0.85, field(p * 2.5 + 13.0));
	vec3 stone = vec3(0.014, 0.14, 0.20) * (0.7 + 0.8 * grain);
	vec3 bottom = mix(sand_color, stone, rock * clusters * shelf * 0.65);
	vec3 normal = normalize(cross(dFdy(terrain), dFdx(terrain)));
	if (normal.y < 0.0) {
		normal = -normal;
	}
	ALBEDO = bottom * (0.72 + 0.34 * dot(normal, normalize(vec3(-0.4, 0.7, 0.5))));
}
