#version 460

layout(push_constant) uniform Frame {
  mat2 to_clip;
  vec4 ink;
  float radius;
};

layout(location = 0) in vec2 position;
layout(location = 1) flat in vec4 ends;

layout(location = 0) out vec4 color;

void main() {
  vec2 offset = position - ends.xy;
  vec2 along = ends.zw - ends.xy;
  float t = clamp(dot(offset, along) / max(dot(along, along), 1e-6), 0.0, 1.0);
  float coverage = clamp(radius + 0.5 - distance(offset, t * along), 0.0, 1.0);
  color = vec4(ink.rgb, ink.a * coverage);
}
