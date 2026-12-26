#!/usr/bin/env bash
# Compiles app/src/main/cpp/shaders to SPIR-V. Run this after changing a shader
# and commit the result. It isn't part of the build because NDK 31 no longer
# comes with glslc. Set GLSLC if it isn't on your PATH; NDK 28 has one in
# shader-tools.
set -euo pipefail
cd "$(dirname "$0")/../app/src/main/cpp/shaders"
for shader in *.vert *.frag; do
  "${GLSLC:-glslc}" --target-env=vulkan1.3 -O "$shader" -o "$shader.spv"
done
