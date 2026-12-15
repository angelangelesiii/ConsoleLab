$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

float hash21(vec2 p) {
  p = fract(p * vec2(127.1, 311.7));
  p += dot(p, p + 19.19);
  return fract(p.x * p.y);
}

float noise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
             mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm(vec2 p) {
  float v = 0.0;
  float a = 0.5;
  for (int i = 0; i < 4; ++i) {
    v += a * noise(p);
    p *= 2.05;
    a *= 0.5;
  }
  return v;
}

void main() {
  vec2 uv = v_coordinates * 0.5 + 0.5;

  // Flowing vertical American walnut wood grain (zero seams, world-locked)
  vec2 wp = vec2(uv.x * 16.0, uv.y * 2.8);
  float warp = fbm(vec2(uv.x * 4.0, uv.y * 3.5)) * 2.6;
  float rings = sin((wp.x + warp) * 3.14159 * 1.65) * 0.5 + 0.5;
  rings = pow(rings, 1.35);
  float pores = noise(vec2(uv.x * 85.0, uv.y * 14.0));
  float fineStreaks = smoothstep(0.65, 0.95, pores);

  vec3 darkWalnut = vec3(0.14, 0.08, 0.045);
  vec3 warmWalnut = vec3(0.32, 0.19, 0.105);
  vec3 highlightWood = vec3(0.42, 0.26, 0.145);

  vec3 col = mix(darkWalnut, warmWalnut, rings);
  col = mix(col, darkWalnut * 0.72, fineStreaks * 0.35);

  // Satin oiled wood curved bevel shading across horizontal thickness
  float curveX = sin(uv.x * 3.14159);
  float spec = pow(max(0.0, sin((uv.x * 0.85 + 0.1) * 3.14159)), 6.0) * 0.12;
  float vertLight = 1.05 - 0.18 * uv.y;
  col = (col * (0.72 + 0.38 * curveX) + highlightWood * spec) * vertLight;

  // Top/bottom chamfer highlights
  vec2 px = uv * v_dimensions;
  col += smoothstep(3.0, 0.0, px.y) * 0.10;
  col -= smoothstep(4.0, 0.0, v_dimensions.y - px.y) * 0.12;

  vec2 halfSize = v_dimensions * 0.5;
  vec2 pLocal = v_coordinates * halfSize;
  float d = sdRoundedRectangle(pLocal, halfSize - vec2(0.5, 0.5), min(4.0, halfSize.x * 0.35));
  float alpha = clamp(0.5 - d, 0.0, 1.0);

  gl_FragColor = clampToAlpha(vec4(clamp(col, 0.0, 1.0) * alpha, alpha));
}
