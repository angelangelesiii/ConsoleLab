$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

void main() {
  // tint.rgb = accent color; tint.a in [0.45..0.55] => Male 3-pin Output XLR (normal); >=0.75 => hovered/patched
  // Cleaner encoding: tint.r > 0.95 && tint.g > 0.95 && tint.b > 0.95 && tint.a < 0.08 => Male XLR!
  // Wait: simpler & zero ambiguity: pass Male flag in tint.b > 0.98 && tint.a < 0.05? Even simpler:
  // Let's use tint.a:
  //   a <= 0.10 : Female XLR normal
  //   a in (0.10, 0.35] : Male XLR normal (3 protruding chrome pins!)
  //   a in (0.35, 0.70] : Female XLR hovered/patched (tint.rgb accent ring)
  //   a > 0.70          : Male XLR hovered/patched (tint.rgb accent ring)
  vec4 tint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  bool isMale = (tint.a > 0.10 && tint.a <= 0.35) || (tint.a > 0.70);
  float accentStrength = (tint.a > 0.35) ? 0.90 : 0.0;

  vec2 p = v_coordinates;
  float aa = max(0.014, 2.0 / max(v_dimensions.x, 8.0));
  vec3 lightDir = normalize(vec3(-0.45, -0.58, 0.68));
  vec3 halfVec = normalize(lightDir + vec3(0.0, 0.0, 1.0));

  float r = length(p);
  vec2 rad = (r > 0.0001) ? (p / r) : vec2(0.0, 0.0);

  // Subtle drop shadow around XLR flange
  float dShadow = length(p - vec2(0.04, 0.06)) - 0.90;
  float shadowA = (1.0 - smoothstep(-0.04, 0.15, dShadow)) * 0.58;

  // Sculpted Neutrik-style circular black flange + subtle top push-tab bulge on Female XLR
  float dFlange = r - 0.90;
  float dTab = isMale ? 1.0 : sdRoundedRectangle(p - vec2(0.0, -0.78), vec2(0.24, 0.16), 0.05);
  float dOuter = min(dFlange, dTab);
  float outerMask = 1.0 - smoothstep(-aa, aa, dOuter);

  float flangeBevel = smoothstep(0.76, 0.91, r);
  vec3 nFlange = normalize(vec3(rad * (0.58 * flangeBevel), 0.82));
  float diff = clamp(dot(nFlange, lightDir), 0.0, 1.0);
  float spec = pow(clamp(dot(nFlange, halfVec), 0.0, 1.0), 42.0);
  vec3 col = vec3(0.11, 0.12, 0.135) * (0.50 + 0.85 * diff) + vec3(0.55, 0.60, 0.68) * spec * 0.32;

  // Top metallic push-release tab (Female XLR only)
  if (!isMale) {
    float latchD = sdRoundedRectangle(p - vec2(0.0, -0.78), vec2(0.16, 0.10), 0.03);
    float latchMask = 1.0 - smoothstep(-aa, aa, latchD);
    vec3 latchCol = vec3(0.68, 0.72, 0.78) * (0.75 + 0.35 * (1.0 - (p.y + 0.88) * 4.0));
    col = mix(col, latchCol, latchMask);
  }

  // Two diagonal recessed mounting screws (top-left & bottom-right)
  vec2 sc1 = p - vec2(-0.62, -0.58);
  vec2 sc2 = p - vec2( 0.62,  0.58);
  float ds1 = length(sc1) - 0.115;
  float ds2 = length(sc2) - 0.115;
  float screwMask = max(1.0 - smoothstep(-aa, aa, ds1), 1.0 - smoothstep(-aa, aa, ds2));
  vec2 scLocal = (ds1 < ds2) ? sc1 : sc2;
  float slot = 1.0 - smoothstep(0.015, 0.032, abs(scLocal.x + scLocal.y) * 0.7);
  vec3 screwCol = mix(vec3(0.38, 0.41, 0.46), vec3(0.08, 0.09, 0.11), slot * 0.85);
  col = mix(col, screwCol, screwMask);

  // Recessed machined outer ring & deep dark XLR bore
  float ringMask = 1.0 - smoothstep(-aa, aa, r - 0.66);
  float boreMask = 1.0 - smoothstep(-aa, aa, r - 0.58);
  vec3 ringCol = (isMale ? vec3(0.56, 0.60, 0.66) : vec3(0.32, 0.35, 0.40)) *
                 (0.60 + 0.58 * clamp(dot(vec3(-rad, 0.5), lightDir), 0.0, 1.0));
  col = mix(col, ringCol, ringMask);

  float wallShade = 0.035 + 0.07 * clamp(dot(vec3(-rad, 0.2), lightDir), 0.0, 1.0);
  vec3 boreCol = vec3(wallShade, wallShade * 1.04, wallShade * 1.12);
  col = mix(col, boreCol, boreMask);

  vec2 pin1 = p - vec2(-0.23, -0.09);
  vec2 pin2 = p - vec2( 0.23, -0.09);
  vec2 pin3 = p - vec2( 0.00,  0.22);

  if (isMale) {
    // 3 protruding bright chrome pins with tiny cast shadows inside bore
    float dpShad = min(length(pin1 - vec2(0.04, 0.05)),
                   min(length(pin2 - vec2(0.04, 0.05)), length(pin3 - vec2(0.04, 0.05))));
    float pinShad = (1.0 - smoothstep(0.07, 0.15, dpShad)) * boreMask * 0.7;
    col *= (1.0 - pinShad);

    float dp = min(length(pin1), min(length(pin2), length(pin3)));
    float pinMask = 1.0 - smoothstep(-aa, aa, dp - 0.105);
    vec2 pNear = (length(pin1) <= length(pin2) && length(pin1) <= length(pin3)) ? pin1 :
                 ((length(pin2) <= length(pin3)) ? pin2 : pin3);
    vec3 nPin = normalize(vec3(pNear * 5.0, 0.75));
    float pDiff = clamp(dot(nPin, lightDir), 0.0, 1.0);
    float pSpec = pow(clamp(dot(nPin, halfVec), 0.0, 1.0), 32.0);
    vec3 pinCol = vec3(0.72, 0.76, 0.82) * (0.55 + 0.65 * pDiff) + vec3(1.0) * pSpec * 0.5;
    col = mix(col, pinCol, pinMask);
  }
  else {
    // 3 metallic-rimmed female XLR sockets
    float dp = min(length(pin1), min(length(pin2), length(pin3)));
    float pinRim = 1.0 - smoothstep(-aa, aa, dp - 0.135);
    float pinHole = 1.0 - smoothstep(-aa, aa, dp - 0.085);
    col = mix(col, vec3(0.46, 0.50, 0.54), pinRim);
    col = mix(col, vec3(0.012, 0.014, 0.018), pinHole);
  }

  // Optional hover/active accent ring
  float accentRing = exp(-pow((r - 0.91) * 28.0, 2.0)) * accentStrength;
  col = mix(col, tint.rgb, accentRing);

  float finalA = max(shadowA, outerMask);
  vec3 outRgb = mix(vec3(0.01, 0.01, 0.015), col, outerMask);
  gl_FragColor = clampToAlpha(vec4(clamp(outRgb, 0.0, 1.0) * finalA, finalA));
}
