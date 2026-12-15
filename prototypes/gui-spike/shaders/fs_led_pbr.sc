$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

void main() {
  // tint.rgb = pure LED emission color; tint.a = intensity (<=0.25 = OFF, >0.25 = ON brightness 0..1)
  vec4 tint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec2 p = v_coordinates; // -1..1 across quad; physical LED lens sits at r <= 0.42, leaving room for optical bloom!
  float aa = max(0.02, 2.2 / max(v_dimensions.x, 8.0));

  float r = length(p);
  float lit = smoothstep(0.22, 0.40, tint.a);
  float power = clamp((tint.a - 0.22) / 0.78, 0.0, 1.0) * lit;

  // Recessed black anodized mounting collar/bezel around lens
  float bezelR = 0.48;
  float lensR = 0.37;
  float bezelMask = 1.0 - smoothstep(-aa, aa, r - bezelR);
  float lensMask = 1.0 - smoothstep(-aa, aa, r - lensR);

  // 3D dome normal for glossy epoxy glass reflection
  vec2 u = p / max(lensR, 0.001);
  float u2 = clamp(dot(u, u), 0.0, 1.0);
  vec3 n = vec3(u * 0.85, sqrt(max(0.01, 1.0 - u2 * 0.72)));
  vec3 lightDir = normalize(vec3(-0.48, -0.56, 0.68));
  vec3 halfVec = normalize(lightDir + vec3(0.0, 0.0, 1.0));
  float spec = pow(clamp(dot(n, halfVec), 0.0, 1.0), 42.0);
  float diff = clamp(dot(n, lightDir), 0.0, 1.0);

  // Dark anodized bezel ring
  vec3 bezelCol = vec3(0.05, 0.055, 0.065) * (0.65 + 0.65 * diff);
  float rimCatch = smoothstep(0.36, 0.46, r) * (1.0 - smoothstep(0.46, 0.50, r)) * diff * 0.22;
  bezelCol += vec3(0.45, 0.48, 0.54) * rimCatch;

  // OFF state: deep translucent tinted epoxy dome + subtle glass specular highlight
  vec3 offLens = tint.rgb * (0.11 + 0.09 * diff) + vec3(0.015, 0.018, 0.022);
  offLens *= (1.0 - 0.42 * smoothstep(0.45, 1.0, length(u)));
  offLens += vec3(0.75, 0.80, 0.86) * spec * 0.42;

  // ON state: intense white-hot center die + saturated optical refraction + crisp dome highlight
  float coreFalloff = exp(-dot(u, u) * 3.4);
  float bodyFalloff = 1.0 - 0.35 * smoothstep(0.35, 1.0, length(u));
  vec3 hotCore = mix(tint.rgb * 1.25, vec3(1.0, 0.99, 0.94), coreFalloff * 0.86);
  vec3 onLens = hotCore * bodyFalloff + vec3(1.0, 1.0, 1.0) * spec * 0.55;

  vec3 lensCol = mix(offLens, onLens, power);

  // Physical optical bloom halo spilling colored light onto the surrounding panel
  float haloTight = exp(-r * r * 6.5) * 0.72 * power;
  float haloWide  = exp(-r * r * 2.2) * 0.34 * power * (1.0 - smoothstep(0.65, 1.0, r));
  float bloomA = clamp(haloTight + haloWide, 0.0, 0.88);

  // Composite bezel + lens + bloom cleanly
  vec3 solidCol = mix(bezelCol, lensCol, lensMask);
  float solidA = bezelMask;

  // Outer bloom blends smoothly over chassis; inside lens stays crisp
  vec3 bloomCol = tint.rgb * 1.15;
  float outA = max(solidA, bloomA);
  vec3 outRgb = mix(bloomCol, solidCol, solidA);
  // Add subtle extra inner scatter on bezel when lit
  outRgb += tint.rgb * (haloTight * 0.32 * (1.0 - lensMask) * solidA);

  gl_FragColor = clampToAlpha(vec4(clamp(outRgb, 0.0, 1.0) * outA, outA));
}
