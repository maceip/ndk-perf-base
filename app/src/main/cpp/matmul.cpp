#include "matmul.h"

#include <algorithm>

#if defined(__aarch64__)
#include <arm_neon.h>
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

namespace {

// Handles the [row_begin, row_end) x [col_begin, col_end) part of c.
void multiply_block(const float* a, const float* b, float* c, size_t inner,
                    size_t cols, size_t row_begin, size_t row_end,
                    size_t col_begin, size_t col_end) {
  for (size_t i = row_begin; i < row_end; ++i) {
    float* out = c + i * cols;
    std::fill(out + col_begin, out + col_end, 0.0f);
    for (size_t k = 0; k < inner; ++k) {
      const float scale = a[i * inner + k];
      const float* in = b + k * cols;
      for (size_t j = col_begin; j < col_end; ++j) out[j] += scale * in[j];
    }
  }
}

}  // namespace

void matmul_portable(const float* a, const float* b, float* c, size_t rows,
                     size_t inner, size_t cols) {
  multiply_block(a, b, c, inner, cols, 0, rows, 0, cols);
}

#if defined(__aarch64__)

// A single digit has one input row. Keep its output in vector registers
// across the inner loop instead of sending it to the 4-row kernel's tail.
static void multiply_row(const float* a, const float* b, float* c, size_t inner,
                         size_t cols) {
  size_t j = 0;
  for (; j + 16 <= cols; j += 16) {
    float32x4x4_t sum = {};
    for (size_t k = 0; k < inner; ++k) {
      const auto in = vld1q_f32_x4(b + k * cols + j);
      for (size_t v = 0; v < 4; ++v) {
        sum.val[v] = vfmaq_n_f32(sum.val[v], in.val[v], a[k]);
      }
    }
    vst1q_f32_x4(c + j, sum);
  }
  // The ten scores need two full vectors and a two-lane tail.
  for (; j + 4 <= cols; j += 4) {
    float32x4_t sum = {};
    for (size_t k = 0; k < inner; ++k) {
      sum = vfmaq_n_f32(sum, vld1q_f32(b + k * cols + j), a[k]);
    }
    vst1q_f32(c + j, sum);
  }
  if (j + 2 <= cols) {
    float32x2_t sum = {};
    for (size_t k = 0; k < inner; ++k) {
      sum = vfma_n_f32(sum, vld1_f32(b + k * cols + j), a[k]);
    }
    vst1_f32(c + j, sum);
    j += 2;
  }
  if (j < cols) multiply_block(a, b, c, inner, cols, 0, 1, j, cols);
}

void matmul_neon(const float* a, const float* b, float* c, size_t rows,
                 size_t inner, size_t cols) {
  if (rows == 1) return multiply_row(a, b, c, inner, cols);

  // Each 4x16 block of c stays in 16 registers for the whole inner loop. The
  // rest are enough to hold 16 columns of b and 4 values of a.
  constexpr size_t kRows = 4;
  constexpr size_t kVectors = 4;
  constexpr size_t kCols = kVectors * 4;
  const size_t block_rows = rows - rows % kRows;
  const size_t block_cols = cols - cols % kCols;

  for (size_t i = 0; i < block_rows; i += kRows) {
    for (size_t j = 0; j < block_cols; j += kCols) {
      float32x4_t sum[kRows][kVectors] = {};
      for (size_t k = 0; k < inner; ++k) {
        const float32x4x4_t in = vld1q_f32_x4(b + k * cols + j);
        for (size_t r = 0; r < kRows; ++r) {
          const float32x4_t scale = vdupq_n_f32(a[(i + r) * inner + k]);
          for (size_t v = 0; v < kVectors; ++v) {
            sum[r][v] = vfmaq_f32(sum[r][v], in.val[v], scale);
          }
        }
      }
      for (size_t r = 0; r < kRows; ++r) {
        for (size_t v = 0; v < kVectors; ++v) {
          vst1q_f32(c + (i + r) * cols + j + v * 4, sum[r][v]);
        }
      }
    }
  }
  multiply_block(a, b, c, inner, cols, 0, block_rows, block_cols, cols);
  multiply_block(a, b, c, inner, cols, block_rows, rows, 0, cols);
}

static constexpr bool supports_sme2_matmul(unsigned long hwcap2) {
  // Some arm64 guests advertise SME2 without the base SME support required
  // by RDSVL. The kernel also needs the FP32 outer-product instructions.
  constexpr unsigned long required =
      HWCAP2_SME | HWCAP2_SME2 | HWCAP2_SME_F32F32;
  return (hwcap2 & required) == required;
}

// AT_HWCAP2 captured from an API 35 arm64 AVD and a Pixel 11 Pro XL.
static_assert(!supports_sme2_matmul(0x000007f33f105383UL));
static_assert(supports_sme2_matmul(0x000051a8bc9af3ffUL));

bool cpu_has_sme2() { return supports_sme2_matmul(getauxval(AT_HWCAP2)); }

void matmul(const float* a, const float* b, float* c, size_t rows, size_t inner,
            size_t cols) {
  // Starting up the SME unit costs more than a tiny multiply saves. On a Tensor
  // G6, NEON is twice as fast at 8x8 and SME2 is about twice as fast at 12x12.
  constexpr size_t kMinSme2Work = 1000;
  // SME2 takes as long for one row as for a whole vector of them. With 4 rows
  // or fewer, NEON is faster or about the same however big the rest is.
  constexpr size_t kMinSme2Rows = 5;
  static const bool has_sme2 = cpu_has_sme2();
  if (has_sme2 && rows >= kMinSme2Rows && rows * inner * cols >= kMinSme2Work) {
    matmul_sme2(a, b, c, rows, inner, cols);
  } else {
    matmul_neon(a, b, c, rows, inner, cols);
  }
}

#else

bool cpu_has_sme2() { return false; }

void matmul(const float* a, const float* b, float* c, size_t rows, size_t inner,
            size_t cols) {
  matmul_portable(a, b, c, rows, inner, cols);
}

#endif
