$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

void main() {
  // tint.rgb = cap base color; tint.a >= 0.75 => raised (unpressed), tint.a < 0.75 => depressed (active/latched)
  vec4 tint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec2 halfSize = v_dimensions * 0.5;
  vec2 pPx = v_coordinates * halfSize;
  float aa = 1.1;

  bool pressed = (tint.a < 0.75);
  bool backlit = (tint.a < 0.50);

  // 1. Recessed black metal panel cutout well
  vec2 wellHalf = halfSize * 0.94;
  float cornerR = max(1.2, min(halfSize.x, halfSize.y) * 0.16);
  float dWell = sdRoundedRectangle(pPx, wellHalf, cornerR);
  float wellMask = 1.0 - smoothstep(-aa, aa, dWell);

  // Subtle chamfer highlight along bottom-right edge of metal panel cutout
  vec3 wellCol = vec3(0.03, 0.034, 0.042);
  float cutoutLip = smoothstep(-aa * 2.0, 0.0, dWell) * (1.0 - smoothstep(0.0, aa * 2.0, dWell));
  wellCol += vec3(0.22, 0.24, 0.28) * cutoutLip * clamp((pPx.y / max(halfSize.y, 1.0)) * 0.5 + 0.5, 0.0, 1.0);

  // 2. Molded hardware pushbutton cap inside the cutout
  vec2 capHalf = halfSize * (pressed ? 0.76 : 0.79);
  vec2 capShift = pressed ? vec2(0.45, 0.65) : vec2(-0.25, -0.35);
  vec2 cp = pPx - capShift;

  // Cast shadow inside cutout well
  float dShad = sdRoundedRectangle(pPx - vec2(pressed ? 0.6 : 1.3, pressed ? 0.8 : 1.7), capHalf, cornerR * 0.85);
  float shadMask = (1.0 - smoothstep(-0.8, 2.2, dShad)) * (pressed ? 0.45 : 0.72);
  wellCol *= (1.0 - shadMask);

  float dCap = sdRoundedRectangle(cp, capHalf, cornerR * 0.85);
  float capMask = 1.0 - smoothstep(-aa, aa, dCap);

  vec2 u = clamp(cp / max(capHalf, vec2(1.0, 1.0)), -1.0, 1.0);
  // Subtle concave-top molded polymer cap shading
  float bevelX = smoothstep(0.70, 0.98, abs(u.x));
  float bevelY = smoothstep(0.70, 0.98, abs(u.y));
  vec3 n = normalize(vec3(u.x * bevelX * 0.65, u.y * bevelY * 0.65 - 0.14 * u.y, 0.82));
  vec3 lightDir = normalize(vec3(-0.38, -0.62, 0.69));
  vec3 halfVec = normalize(lightDir + vec3(0.0, 0.0, 1.0));
  float diff = clamp(dot(n, lightDir), 0.0, 1.0);
  float spec = pow(clamp(dot(n, halfVec), 0.0, 1.0), 28.0);

  // Tactile top catchlight and bottom shadow bevel
  float topEdge = smoothstep(0.68, 0.94, -u.y) * (pressed ? 0.10 : 0.24);
  float botEdge = smoothstep(0.68, 0.96,  u.y) * (pressed ? 0.26 : 0.18);

  vec3 capCol = tint.rgb * ((pressed ? 0.56 : 0.66) + 0.52 * diff);
  capCol += vec3(0.95, 0.97, 1.0) * (spec * 0.18 + topEdge);
  capCol *= (1.0 - botEdge * 0.65);

  if (backlit) {
    // Diffused internal translucent glow when backlit key is armed/active
    float centerGlow = exp(-dot(u, u) * 1.45);
    capCol = mix(capCol, tint.rgb * 1.35 + vec3(0.20, 0.15, 0.10), centerGlow * 0.65);
  }

  vec3 finalCol = mix(wellCol, capCol, capMask);
  float finalA = max(wellMask, capMask);
  gl_FragColor = clampToAlpha(vec4(clamp(finalCol, 0.0, 1.0) * finalA, finalA));
}
