#include "digit_network.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "gtest/gtest.h"

namespace {

// Written by tools/train_digits.py, which describes the format.
constexpr unsigned char kSamples[] = {
#embed "../../androidTest/assets/digit_samples.bin"
};

// The scores have to match what PyTorch got for the same strokes.
TEST(DigitNetwork, MatchesTraining) {
  const unsigned char* next = kSamples;
  for (int digit = 0; digit < 10; ++digit) {
    SCOPED_TRACE(digit);
    int32_t count;
    memcpy(&count, next, sizeof(count));
    next += sizeof(count);
    std::vector<Segment> strokes(static_cast<size_t>(count));
    memcpy(strokes.data(), next, strokes.size() * sizeof(Segment));
    next += strokes.size() * sizeof(Segment);
    DigitScores expected;
    memcpy(expected.data(), next, sizeof(expected));
    next += sizeof(expected);

    const DigitScores actual = score_digit(draw_digit_image(strokes));
    for (size_t i = 0; i < actual.size(); ++i) {
      EXPECT_NEAR(expected[i], actual[i], 1e-3f);
    }
    EXPECT_EQ(digit, std::ranges::max_element(actual) - actual.begin());
  }
  EXPECT_EQ(std::end(kSamples), next);
}

TEST(DigitImage, IsEmptyWithoutStrokes) {
  EXPECT_EQ(DigitImage{}, draw_digit_image({}));
}

TEST(DigitImage, PutsTapInTheMiddle) {
  const Segment tap = {500.0f, 900.0f, 500.0f, 900.0f};
  const DigitImage image = draw_digit_image({&tap, 1});
  constexpr size_t kMiddle = kDigitImageSize / 2;
  EXPECT_GT(image[kMiddle * kDigitImageSize + kMiddle], 0.9f);
  EXPECT_EQ(0.0f, image[0]);
}

}  // namespace
