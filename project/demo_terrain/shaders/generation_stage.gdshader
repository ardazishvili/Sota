shader_type spatial;

uniform vec4 biome_color : source_color = vec4(0.7, 0.7, 0.7, 1.0);

void fragment() {
	ALBEDO = biome_color.rgb;
	ROUGHNESS = 1.0;
}
