shader_type spatial;

uniform sampler2D water_texture : source_color;
uniform sampler2D plain_texture : source_color;
uniform sampler2D mountain_texture : source_color;
uniform vec4 land_cover_color : source_color = vec4(0.55, 0.65, 0.43, 1.0);
uniform vec4 snow_color : source_color = vec4(0.9, 0.96, 1.0, 1.0);
uniform bool snow_covered = false;
// -1 uses elevation, 0 forces land, and 1 forces water.
uniform int water_override = -1;

void fragment() {
	vec3 world_vertex = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	bool water = water_override == -1 ? world_vertex.y < 0.0 : water_override == 1;
	if (water) {
		ALBEDO = texture(water_texture, UV).rgb;
	} else {
		float detail = texture(plain_texture, UV).g;
		vec3 base_color = snow_covered ? snow_color.rgb : land_cover_color.rgb;
		ALBEDO = base_color * mix(0.82, 1.12, detail);
	}
}
