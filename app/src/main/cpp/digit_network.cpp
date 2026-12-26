#include "digit_network.h"

#include <algorithm>
#include <cstddef>

#include "matmul.h"

namespace {

constexpr size_t kInputs = kDigitImageSize * kDigitImageSize;
constexpr size_t kHidden = 128;
constexpr size_t kOutputs = std::tuple_size_v<DigitScores>;

// Trained by tools/train_digits.py, which writes the arrays in this order.
struct Weights {
  float hidden[kInputs * kHidden];
  float hidden_bias[kHidden];
  float output[kHidden * kOutputs];
  float output_bias[kOutputs];
};

alignas(Weights) constexpr unsigned char kWeights[] = {
#embed "digits.bin"
};
static_assert(sizeof(kWeights) == sizeof(Weights));

}  // namespace

DigitScores score_digit(const DigitImage& image) {
  const auto& weights = reinterpret_cast<const Weights&>(kWeights);

  std::array<float, kHidden> hidden;
  matmul(image.data(), weights.hidden, hidden.data(), 1, kInputs, kHidden);
  for (size_t i = 0; i < kHidden; ++i) {
    hidden[i] = std::max(hidden[i] + weights.hidden_bias[i], 0.0f);
  }

  DigitScores scores;
  matmul(hidden.data(), weights.output, scores.data(), 1, kHidden, kOutputs);
  for (size_t i = 0; i < kOutputs; ++i) scores[i] += weights.output_bias[i];
  return scores;
}
