$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}

float noise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
             mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x), u.y);
}

void main() {
  vec2 uv = v_coordinates * 0.5 + 0.5;
  vec4 base = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec3 col = base.rgb;

  // Anisotropic horizontal brushed anodized aluminum hairlines
  float brush1 = noise(vec2(uv.x * 22.0, uv.y * 220.0));
  float brush2 = noise(vec2(uv.x * 65.0, uv.y * 460.0));
  float hair = (brush1 - 0.5) * 0.055 + (brush2 - 0.5) * 0.032;

  // Classic studio brushed metallic diagonal reflection sheen
  float sheen = exp(-pow((uv.x - 0.38 - uv.y * 0.22) * 2.8, 2.0)) * 0.14;
  float sheen2 = exp(-pow((uv.x - 0.78 - uv.y * 0.18) * 4.5, 2.0)) * 0.07;
  col = col * (0.94 + 0.14 * (1.0 - uv.y)) + vec3(0.45, 0.65, 1.0) * (sheen + sheen2) + hair;

  // Machined 1U rack perimeter bevel
  vec2 px = uv * v_dimensions;
  col += smoothstep(2.5, 0.0, px.y) * 0.16;
  col += smoothstep(2.5, 0.0, px.x) * 0.08;
  col -= smoothstep(3.0, 0.0, v_dimensions.y - px.y) * 0.16;
  col -= smoothstep(3.0, 0.0, v_dimensions.x - px.x) * 0.10;

  vec2 halfSize = v_dimensions * 0.5;
  vec2 pLocal = v_coordinates * halfSize;
  float d = sdRoundedRectangle(pLocal, halfSize - vec2(0.5, 0.5), 3.0);
  float alpha = clamp(0.5 - d, 0.0, 1.0) * base.a;

  gl_FragColor = clampToAlpha(vec4(clamp(col, 0.0, 1.0) * alpha, alpha));
}
