#version 460

// Draws one segment of a stroke as a rectangle that is just big enough to hold
// it and its round ends. Units are pixels from the middle of the canvas.

layout(push_constant) uniform Frame {
  mat2 to_clip;
  vec4 ink;
  float radius;
};

layout(location = 0) in vec4 segment;

layout(location = 0) out vec2 position;
layout(location = 1) flat out vec4 ends;

void main() {
  vec2 along = segment.zw - segment.xy;
  float size = length(along);
  along = size > 0.0 ? along / size : vec2(1.0, 0.0);
  vec2 across = vec2(-along.y, along.x);

  // An extra pixel on every side leaves room for the smooth edge.
  float reach = radius + 1.0;
  bool at_end = (gl_VertexIndex & 1) != 0;
  bool at_side = (gl_VertexIndex & 2) != 0;
  position = at_end ? segment.zw + along * reach : segment.xy - along * reach;
  position += at_side ? across * reach : -across * reach;
  ends = segment;
  gl_Position = vec4(to_clip * position, 0.0, 1.0);
}
