shader_type spatial;

//render_mode wireframe, unshaded;

uniform sampler2D water_texture : source_color;
uniform sampler2D plain_texture : source_color;
uniform sampler2D hill_texture : source_color;
uniform sampler2D mountain_texture : source_color;

uniform float top_offset;
uniform float bottom_offset;
uniform float hill_level_ratio;

void vertex() {
        VERTEX.y += 0.0;
}

void fragment() {
  float amplitude = max(abs(top_offset) + abs(bottom_offset), 0.0001);
  float hill_ratio = clamp(hill_level_ratio, 0.0001, 0.9999);
  float first_coef = 1.0 / hill_ratio;
  float second_coef = 1.0 / (1.0 - hill_ratio);

  vec3 world_vertex = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
  float h = clamp((world_vertex.y - bottom_offset) / amplitude, 0.0, 1.0);
  if (world_vertex.y < 0.0) {
    ALBEDO = texture(water_texture, UV).rgb;
  } else if (h <= hill_ratio) {
    ALBEDO = mix(texture(plain_texture, UV), texture(hill_texture, UV), h * first_coef).rgb;
  } else {
    ALBEDO = mix(texture(hill_texture, UV), texture(mountain_texture, UV), (h - hill_ratio) * second_coef).rgb;
  }
}
