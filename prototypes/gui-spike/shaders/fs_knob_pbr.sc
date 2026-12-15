$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

void main() {
  vec4 capTint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec2 p = v_coordinates;
  float aa = max(0.014, 2.1 / max(v_dimensions.x, 8.0));

  vec3 lightDir = normalize(vec3(-0.46, -0.60, 0.65));
  vec3 viewDir = vec3(0.0, 0.0, 1.0);
  vec3 halfVec = normalize(lightDir + viewDir);

  // 1. Directional tabletop drop shadow + tight contact AO
  vec2 shadowP = p - vec2(0.11, 0.15);
  float dShadow = length(shadowP) - 0.76;
  float castShadow = (1.0 - smoothstep(-0.08, 0.25, dShadow)) * 0.68;
  float aoShadow = (1.0 - smoothstep(-0.04, 0.13, length(p) - 0.80)) * 0.50;
  float shadowA = clamp(castShadow + aoShadow, 0.0, 0.82);

  // 2. Authentic fine-knurled dark charcoal/black tapered hardware knob skirt (24 fine ridges)
  float r = length(p);
  float ang = atan2(p.y, p.x);
  float knurl = cos(ang * 24.0);
  float skirtRadius = 0.79 + knurl * 0.015;
  float dSkirt = r - skirtRadius;
  float skirtMask = 1.0 - smoothstep(-aa, aa, dSkirt);

  vec2 radDir = (r > 0.0001) ? (p / r) : vec2(0.0, 0.0);
  vec2 tanDir = vec2(-radDir.y, radDir.x);
  float slope = smoothstep(0.56, 0.80, r);
  vec3 nSkirt = normalize(vec3(radDir * (0.72 * slope) + tanDir * (-sin(ang * 24.0) * 0.26 * slope), 0.72));
  float diffSkirt = clamp(dot(nSkirt, lightDir), 0.0, 1.0);
  float specSkirt = pow(clamp(dot(nSkirt, halfVec), 0.0, 1.0), 34.0);
  vec3 skirtCol = vec3(0.065, 0.070, 0.078) * (0.42 + 1.05 * diffSkirt) + vec3(0.32, 0.34, 0.38) * specSkirt * 0.55;

  // Crisp stepped recessed seam ring between black skirt and colored top cap
  float grooveRing = exp(-pow((r - 0.585) * 32.0, 2.0));
  skirtCol *= (1.0 - 0.75 * grooveRing);

  // 3. Satin-matte color-coded molded top cap (cap-to-skirt ratio ~0.57/0.79)
  float capRadius = 0.575;
  float dCap = r - capRadius;
  float capMask = 1.0 - smoothstep(-aa, aa, dCap);

  float capBevel = smoothstep(0.42, 0.575, r);
  vec3 nCap = normalize(vec3(radDir * (0.48 * capBevel + 0.08 * (r / capRadius)), 0.90));
  float diffCap = clamp(dot(nCap, lightDir), 0.0, 1.0);
  float specCap = pow(clamp(dot(nCap, halfVec), 0.0, 1.0), 28.0);
  float rimCatch = smoothstep(0.48, 0.565, r) * clamp(dot(nCap, lightDir), 0.0, 1.0) * 0.24;

  vec3 baseCap = capTint.rgb;
  vec3 capCol = baseCap * (0.50 + 0.68 * diffCap) + vec3(1.0, 0.99, 0.97) * (specCap * 0.22 + rimCatch);

  // Subtle matte polymer texture
  float lathe = sin(r * 110.0) * 0.008;
  capCol += lathe;

  vec3 finalCol = vec3(0.01, 0.012, 0.016);
  float finalA = shadowA;

  finalCol = mix(finalCol, skirtCol, skirtMask);
  finalA = max(finalA, skirtMask);

  finalCol = mix(finalCol, capCol, capMask);
  finalA = max(finalA, capMask);

  gl_FragColor = clampToAlpha(vec4(clamp(finalCol, 0.0, 1.0) * finalA, finalA));
}
