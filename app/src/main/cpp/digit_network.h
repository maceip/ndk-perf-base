#pragma once

#include <array>

#include "digit_image.h"

// How sure the network is of each digit. The highest score is its answer.
using DigitScores = std::array<float, 10>;

DigitScores score_digit(const DigitImage& image);
