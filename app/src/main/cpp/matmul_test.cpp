#include "matmul.h"

#include <cstddef>
#include <tuple>
#include <vector>

#include "gtest/gtest.h"

namespace {

// Small whole numbers, so every product and sum is exact and the
// implementations have to agree bit for bit whatever order they add in.
std::vector<float> make_matrix(size_t size, unsigned seed) {
  std::vector<float> values(size);
  for (float& value : values) {
    seed = seed * 1103515245 + 12345;
    value = static_cast<float>(static_cast<int>((seed >> 16) % 17) - 8);
  }
  return values;
}

using Shape = std::tuple<size_t, size_t, size_t>;

class MatmulTest : public testing::TestWithParam<Shape> {
 protected:
  void check(MatmulFn* multiply) {
    const auto [rows, inner, cols] = GetParam();
    const std::vector<float> a = make_matrix(rows * inner, 1);
    const std::vector<float> b = make_matrix(inner * cols, 2);

    std::vector<float> expected(rows * cols);
    for (size_t i = 0; i < rows; ++i) {
      for (size_t j = 0; j < cols; ++j) {
        for (size_t k = 0; k < inner; ++k) {
          expected[i * cols + j] += a[i * inner + k] * b[k * cols + j];
        }
      }
    }

    // The extra element catches writes past the end.
    std::vector<float> actual(rows * cols + 1, -12345.0f);
    multiply(a.data(), b.data(), actual.data(), rows, inner, cols);
    EXPECT_EQ(-12345.0f, actual.back());
    actual.pop_back();
    EXPECT_EQ(expected, actual);
  }
};

TEST_P(MatmulTest, Portable) { check(matmul_portable); }

TEST_P(MatmulTest, Best) { check(matmul); }

#if defined(__aarch64__)
TEST_P(MatmulTest, SupportedArmKernels) {
  // The Android JUnit bridge reports GTEST_SKIP as an assertion failure.
  check(matmul_neon);
  if (cpu_has_sme2()) check(matmul_sme2);
}
#endif

// Sizes on, just below and just above the block sizes, plus empty ones.
INSTANTIATE_TEST_SUITE_P(Shapes, MatmulTest,
                         testing::Values(Shape{1, 784, 128}, Shape{1, 128, 10},
                                         Shape{1, 5, 31}, Shape{1, 0, 10},
                                         Shape{1, 1, 1}, Shape{3, 5, 7},
                                         Shape{4, 8, 16}, Shape{16, 16, 64},
                                         Shape{15, 9, 63}, Shape{17, 9, 65},
                                         Shape{33, 31, 100}, Shape{64, 64, 64},
                                         Shape{5, 0, 5}, Shape{0, 5, 5}));

}  // namespace
