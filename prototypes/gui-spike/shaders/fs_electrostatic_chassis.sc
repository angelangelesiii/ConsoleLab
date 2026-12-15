$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

float hash21(vec2 p) {
  p = fract(p * vec2(234.34, 435.345));
  p += dot(p, p + 34.23);
  return fract(p.x * p.y);
}

float valueNoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = hash21(i);
  float b = hash21(i + vec2(1.0, 0.0));
  float c = hash21(i + vec2(0.0, 1.0));
  float d = hash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void main() {
  vec2 uv = v_coordinates * 0.5 + 0.5;
  vec4 base = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec3 col = base.rgb;

  // World-locked electrostatic powder-coat metal micro-stipple (zero tiling seams!)
  vec2 worldScale = vec2(576.0, 513.0);
  vec2 grainUv = uv * worldScale;
  float fine = valueNoise(grainUv * 2.2);
  float micro = valueNoise(grainUv * 5.8 + 13.7);
  float sparkle = smoothstep(0.82, 0.99, hash21(floor(grainUv * 3.8)));

  // Compute micro-normal perturbation from stipple field for overhead studio lighting
  float eps = 0.25;
  float hL = valueNoise((grainUv - vec2(eps, 0.0)) * 2.2);
  float hR = valueNoise((grainUv + vec2(eps, 0.0)) * 2.2);
  float hD = valueNoise((grainUv - vec2(0.0, eps)) * 2.2);
  float hU = valueNoise((grainUv + vec2(0.0, eps)) * 2.2);
  vec3 n = normalize(vec3((hL - hR) * 0.42, (hD - hU) * 0.42, 1.0));
  vec3 lightDir = normalize(vec3(-0.35, -0.45, 0.82));
  float diff = clamp(dot(n, lightDir), 0.0, 1.0);

  // Subtle studio softbox falloff across panel
  float softbox = 1.06 - 0.14 * length((uv - vec2(0.42, 0.26)) * vec2(1.1, 1.25));
  col = col * (0.90 + 0.16 * diff) * softbox;
  col += (fine - 0.5) * 0.020 + (micro - 0.5) * 0.014 + sparkle * 0.018;

  // Machined CNC chassis perimeter bevel
  vec2 px = uv * v_dimensions;
  float dLeft = px.x;
  float dRight = v_dimensions.x - px.x;
  float dTop = px.y;
  float dBottom = v_dimensions.y - px.y;

  float topEdge = smoothstep(3.0, 0.0, dTop);
  float leftEdge = smoothstep(3.0, 0.0, dLeft);
  float botEdge = smoothstep(4.0, 0.0, dBottom);
  float rightEdge = smoothstep(4.0, 0.0, dRight);

  col += (topEdge * 0.08 + leftEdge * 0.04);
  col -= (botEdge * 0.10 + rightEdge * 0.05);

  // Rounded corner alpha mask
  vec2 halfSize = v_dimensions * 0.5;
  vec2 pLocal = v_coordinates * halfSize;
  float r = min(6.0, min(halfSize.x, halfSize.y) * 0.2);
  float d = sdRoundedRectangle(pLocal, halfSize - vec2(0.5, 0.5), r);
  float alpha = clamp(0.5 - d, 0.0, 1.0) * base.a;

  gl_FragColor = clampToAlpha(vec4(clamp(col, 0.0, 1.0) * alpha, alpha));
}
