$input v_coordinates, v_dimensions, v_shader_values, v_position, v_gradient_pos, v_gradient_pos2, v_gradient_texture_pos

#include <shader_include.sh>

SAMPLER2D(s_gradient, 0);

void main() {
  vec4 capTint = gradient(s_gradient, v_gradient_texture_pos, v_gradient_pos, v_gradient_pos2, v_position);
  vec2 halfSize = v_dimensions * 0.5;
  vec2 pPx = v_coordinates * halfSize;
  float aa = 1.15;

  // Offset drop shadow onto matte slate fader bed
  vec2 bodyHalf = halfSize * vec2(0.78, 0.84);
  float cornerR = max(1.6, min(bodyHalf.x, bodyHalf.y) * 0.14);
  float dShadow = sdRoundedRectangle(pPx - vec2(halfSize.x * 0.16, halfSize.y * 0.12), bodyHalf, cornerR);
  float shadowA = (1.0 - smoothstep(-1.5, max(4.5, halfSize.x * 0.36), dShadow)) * 0.70;

  // Sculpted 100mm studio console fader cap (double-wing concave saddle)
  float dBody = sdRoundedRectangle(pPx, bodyHalf, cornerR);
  float bodyMask = 1.0 - smoothstep(-aa, aa, dBody);

  vec2 u = clamp(pPx / max(bodyHalf, vec2(1.0, 1.0)), -1.0, 1.0);

  // Authentic double-stepped concave saddle profile:
  // Upper wing (u.y < -0.15) slopes smoothly into center finger trough; lower wing (u.y > 0.15) slopes up cleanly
  float saddleSlopeY = sin(u.y * 2.15) * 0.65;
  float edgeSteepY = smoothstep(0.80, 0.99, abs(u.y)) * sign(u.y) * 0.55;
  float sideSlopeX = smoothstep(0.74, 0.99, abs(u.x)) * sign(u.x) * 0.55;
  vec3 n = normalize(vec3(sideSlopeX, saddleSlopeY + edgeSteepY, 0.78));

  vec3 lightDir = normalize(vec3(-0.32, -0.64, 0.70));
  vec3 halfVec = normalize(lightDir + vec3(0.0, 0.0, 1.0));
  float diff = clamp(dot(n, lightDir), 0.0, 1.0);
  float spec = pow(clamp(dot(n, halfVec), 0.0, 1.0), 30.0);

  // Soft recessed shadow inside the center concave dish
  float troughShadow = exp(-u.y * u.y * 9.0) * 0.12;
  float topEdgeLip = smoothstep(0.76, 0.96, -u.y) * 0.18;
  float sideDarken = smoothstep(0.78, 0.99, abs(u.x)) * 0.20;

  vec3 col = capTint.rgb * (0.62 + 0.50 * diff - troughShadow);
  col += vec3(0.98, 0.99, 1.0) * (spec * 0.22 + topEdgeLip);
  col *= (1.0 - sideDarken);

  // Subtle horizontal molded wing step lines at u.y = +/- 0.56 (iconic hardware fader detail)
  float wingStep = exp(-pow((abs(u.y) - 0.56) * 24.0, 2.0)) * 0.12;
  col *= (1.0 - wingStep);

  // High-contrast inlaid center calibration line:
  // Dark charcoal groove on bright white caps; crisp ivory line on orange/red/dark caps!
  float capLuma = dot(capTint.rgb, vec3(0.299, 0.587, 0.114));
  vec3 lineCol = (capLuma > 0.62) ? vec3(0.14, 0.16, 0.20) : vec3(0.97, 0.98, 1.0);
  float lineMask = 1.0 - smoothstep(0.032, 0.068, abs(u.y));
  float lineSpan = 1.0 - smoothstep(0.86, 0.94, abs(u.x));
  col = mix(col, lineCol, lineMask * lineSpan * 0.92);

  float finalA = max(shadowA, bodyMask);
  vec3 outRgb = mix(vec3(0.01, 0.012, 0.016), col, bodyMask);
  gl_FragColor = clampToAlpha(vec4(clamp(outRgb, 0.0, 1.0) * finalA, finalA));
}
