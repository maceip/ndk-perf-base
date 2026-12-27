#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "digit_image.h"

// Rasterize the same round-ended stroke for the network and the CPU display.
// The caller chooses how to composite each covered pixel.
template <class Paint>
void rasterize(const Segment& segment, float radius, size_t width,
               size_t height, Paint paint) {
  const auto [x0, y0, x1, y1] = segment;
  const auto pixel = [](float position, size_t limit) {
    return static_cast<size_t>(
        std::clamp(position, 0.0f, static_cast<float>(limit)));
  };
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float length_squared = dx * dx + dy * dy;

  // Only the pixels close enough to be covered by this segment.
  const float reach = radius + 1.0f;
  const size_t row_end = pixel(std::max(y0, y1) + reach, height);
  const size_t col_begin = pixel(std::min(x0, x1) - reach, width);
  const size_t col_end = pixel(std::max(x0, x1) + reach, width);
  for (size_t row = pixel(std::min(y0, y1) - reach, height); row < row_end;
       ++row) {
    for (size_t col = col_begin; col < col_end; ++col) {
      const float px = static_cast<float>(col) + 0.5f - x0;
      const float py = static_cast<float>(row) + 0.5f - y0;
      const float along =
          length_squared > 0.0f
              ? std::clamp((px * dx + py * dy) / length_squared, 0.0f, 1.0f)
              : 0.0f;
      const float ox = px - along * dx;
      const float oy = py - along * dy;
      // Unlike std::hypot, this compiles to a single instruction.
      const float distance = std::sqrt(ox * ox + oy * oy);
      const float ink = std::clamp(radius + 0.5f - distance, 0.0f, 1.0f);
      if (ink > 0) paint(row, col, ink);
    }
  }
}
