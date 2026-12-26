#pragma once

#include <array>
#include <cstddef>
#include <span>

// A straight piece of a pen stroke, in any units, with y pointing down. A tap
// is a segment whose ends are the same.
struct Segment {
  float x0, y0, x1, y1;
};

constexpr size_t kDigitImageSize = 28;
using DigitImage = std::array<float, kDigitImageSize * kDigitImageSize>;

// Draws the strokes the way the MNIST digits are drawn: scaled to fit a 20x20
// box, with the center of the ink in the middle of the image. 0 is background
// and 1 is ink. Returns an empty image if there are no segments.
DigitImage draw_digit_image(std::span<const Segment> segments);
