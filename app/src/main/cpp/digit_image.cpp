#include "digit_image.h"

#include <algorithm>
#include <cmath>
#include <limits>

DigitImage draw_digit_image(std::span<const Segment> segments) {
  // Half the thickness of a stroke in a typical MNIST digit.
  constexpr float kRadius = 1.2f;
  constexpr float kBox = 20.0f - 2.0f * kRadius;
  constexpr float kMiddle = static_cast<float>(kDigitImageSize) / 2.0f;

  DigitImage image = {};
  if (segments.empty()) return image;

  float left = std::numeric_limits<float>::max();
  float top = left;
  float right = std::numeric_limits<float>::lowest();
  float bottom = right;
  // The center of the ink, weighting each segment by its length. The tiny extra
  // weight keeps this defined for a single tap.
  float weight = 0.0f;
  float center_x = 0.0f;
  float center_y = 0.0f;
  for (const Segment& s : segments) {
    left = std::min({left, s.x0, s.x1});
    right = std::max({right, s.x0, s.x1});
    top = std::min({top, s.y0, s.y1});
    bottom = std::max({bottom, s.y0, s.y1});
    const float length = std::hypot(s.x1 - s.x0, s.y1 - s.y0) + 1e-6f;
    weight += length;
    center_x += length * (s.x0 + s.x1) / 2.0f;
    center_y += length * (s.y0 + s.y1) / 2.0f;
  }
  center_x /= weight;
  center_y /= weight;
  const float extent = std::max(right - left, bottom - top);
  const float scale = extent > 0.0f ? kBox / extent : 1.0f;

  const auto pixel = [](float position) {
    return static_cast<size_t>(
        std::clamp(position, 0.0f, static_cast<float>(kDigitImageSize)));
  };
  for (const Segment& s : segments) {
    const float x0 = (s.x0 - center_x) * scale + kMiddle;
    const float y0 = (s.y0 - center_y) * scale + kMiddle;
    const float x1 = (s.x1 - center_x) * scale + kMiddle;
    const float y1 = (s.y1 - center_y) * scale + kMiddle;
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float length_squared = dx * dx + dy * dy;

    // Only the pixels close enough to be covered by this segment.
    constexpr float kReach = kRadius + 1.0f;
    const size_t row_end = pixel(std::max(y0, y1) + kReach);
    const size_t col_begin = pixel(std::min(x0, x1) - kReach);
    const size_t col_end = pixel(std::max(x0, x1) + kReach);
    for (size_t row = pixel(std::min(y0, y1) - kReach); row < row_end; ++row) {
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
        const float ink = std::clamp(kRadius + 0.5f - distance, 0.0f, 1.0f);
        float& value = image[row * kDigitImageSize + col];
        value = std::max(value, ink);
      }
    }
  }
  return image;
}
