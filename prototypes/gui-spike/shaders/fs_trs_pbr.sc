$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

float sdHexagon(vec2 p, float r) {
  const vec3 k = vec3(-0.866025404, 0.5, 0.577350269);
  p = abs(p);
  p -= 2.0 * min(dot(k.xy, p), 0.0) * k.xy;
  p -= vec2(clamp(p.x, -k.z * r, k.z * r), r);
  return length(p) * sign(p.y);
}

void main() {
  vec4 tint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec2 p = v_coordinates;
  float aa = max(0.018, 2.2 / max(v_dimensions.x, 8.0));
  vec3 lightDir = normalize(vec3(-0.45, -0.58, 0.68));
  vec3 halfVec = normalize(lightDir + vec3(0.0, 0.0, 1.0));

  float r = length(p);
  vec2 rad = (r > 0.0001) ? (p / r) : vec2(0.0, 0.0);

  // Drop shadow under hex nut
  float dShadow = sdHexagon(p - vec2(0.06, 0.08), 0.78);
  float shadowA = (1.0 - smoothstep(-0.04, 0.18, dShadow)) * 0.58;

  // Machined 6-sided chrome hex nut
  float dHex = sdHexagon(p, 0.78);
  float hexMask = 1.0 - smoothstep(-aa, aa, dHex);

  float facet = smoothstep(0.62, 0.80, r);
  vec3 nHex = normalize(vec3(rad * (0.62 * facet), 0.78));
  float diff = clamp(dot(nHex, lightDir), 0.0, 1.0);
  float spec = pow(clamp(dot(nHex, halfVec), 0.0, 1.0), 48.0);
  vec3 col = vec3(0.56, 0.60, 0.66) * (0.48 + 0.75 * diff) + vec3(0.95, 0.97, 1.0) * spec * 0.55;

  // Threaded sleeve collar + dark recessed 1/4-inch bore
  float collarMask = 1.0 - smoothstep(-aa, aa, r - 0.58);
  float sleeveMask = 1.0 - smoothstep(-aa, aa, r - 0.48);
  float boreMask = 1.0 - smoothstep(-aa, aa, r - 0.36);

  col = mix(col, vec3(0.24, 0.27, 0.31), collarMask);
  col = mix(col, vec3(0.72, 0.76, 0.82) * (0.55 + 0.5 * clamp(dot(vec3(-rad, 0.5), lightDir), 0.0, 1.0)), sleeveMask);
  col = mix(col, vec3(0.018, 0.020, 0.025), boreMask);

  // Optional hover/active halo
  float halo = exp(-pow((r - 0.84) * 24.0, 2.0)) * tint.a;
  col = mix(col, tint.rgb, halo * 0.9);

  float finalA = max(shadowA, hexMask);
  vec3 outRgb = mix(vec3(0.01, 0.01, 0.015), col, hexMask);
  gl_FragColor = clampToAlpha(vec4(clamp(outRgb, 0.0, 1.0) * finalA, finalA));
}
