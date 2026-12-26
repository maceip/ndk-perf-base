#if defined(__aarch64__)

#include <arm_sme.h>

#include <memory>

#include "matmul.h"

// SME2 is enabled per function rather than with -march for this file. With
// -march, any inline function from a header could be compiled with SME2
// instructions here and then be the copy the linker keeps for the whole
// library, which would crash on every CPU without SME2.
#define TARGET_SME2 __attribute__((target("sme2")))

namespace {

// Rearranges a into panels of svcntw() rows, stored column by column, so that
// multiply_panels() can load a column of a with one instruction. Writing a ZA
// tile by rows and reading it by columns does the transpose.
__arm_locally_streaming __arm_new("za") TARGET_SME2
    void pack_panels(const float* a, float* packed_a, size_t rows,
                     size_t inner) {
  const uint64_t width = svcntw();
  const svbool_t all = svptrue_b32();
  for (uint64_t i = 0; i < rows; i += width) {
    const uint64_t height = rows - i < width ? rows - i : width;
    float* panel = packed_a + i * inner;
    for (uint64_t k = 0; k < inner; k += width) {
      const svbool_t in_inner = svwhilelt_b32(k, uint64_t{inner});
      const uint64_t columns = inner - k < width ? inner - k : width;
      svzero_mask_za(0x11);  // Only tile 0, for panels with missing rows.
      for (uint64_t r = 0; r < height; ++r) {
        svld1_hor_za32(0, static_cast<uint32_t>(r), in_inner,
                       a + (i + r) * inner + k);
      }
      for (uint64_t col = 0; col < columns; ++col) {
        svst1_ver_za32(0, static_cast<uint32_t>(col), all,
                       panel + (k + col) * width);
      }
    }
  }
}

// Accumulates one outer product per step of the inner dimension into the ZA
// tiles, which hold a block of c that is one vector tall and four wide.
__arm_locally_streaming __arm_new("za") TARGET_SME2
    void multiply_panels(const float* packed_a, const float* b, float* c,
                         size_t rows, size_t inner, size_t cols) {
  const uint64_t width = svcntw();
  for (uint64_t i = 0; i < rows; i += width) {
    const uint64_t height = rows - i < width ? rows - i : width;
    const svbool_t in_rows = svwhilelt_b32(i, uint64_t{rows});
    const float* panel = packed_a + i * inner;

    for (uint64_t j = 0; j < cols; j += 4 * width) {
      const uint64_t end = cols;
      const svcount_t in_cols = svwhilelt_c32(j, end, 4);
      const svbool_t in_cols0 = svwhilelt_b32(j, end);
      const svbool_t in_cols1 = svwhilelt_b32(j + width, end);
      const svbool_t in_cols2 = svwhilelt_b32(j + 2 * width, end);
      const svbool_t in_cols3 = svwhilelt_b32(j + 3 * width, end);

      svzero_za();
      for (uint64_t k = 0; k < inner; ++k) {
        const svfloat32_t col = svld1(in_rows, panel + k * width);
        const svfloat32x4_t row = svld1_x4(in_cols, b + k * cols + j);
        svmopa_za32_m(0, in_rows, in_cols0, col, svget4(row, 0));
        svmopa_za32_m(1, in_rows, in_cols1, col, svget4(row, 1));
        svmopa_za32_m(2, in_rows, in_cols2, col, svget4(row, 2));
        svmopa_za32_m(3, in_rows, in_cols3, col, svget4(row, 3));
      }

      for (uint64_t r = 0; r < height; ++r) {
        float* out = c + (i + r) * cols + j;
        const auto slice = static_cast<uint32_t>(r);
        svst1_hor_za32(0, slice, in_cols0, out);
        svst1_hor_za32(1, slice, in_cols1, out + width);
        svst1_hor_za32(2, slice, in_cols2, out + 2 * width);
        svst1_hor_za32(3, slice, in_cols3, out + 3 * width);
      }
    }
  }
}

}  // namespace

TARGET_SME2 void matmul_sme2(const float* a, const float* b, float* c,
                             size_t rows, size_t inner, size_t cols) {
  const size_t width = svcntsw();
  const size_t panels = (rows + width - 1) / width;
  const std::unique_ptr<float[]> packed(new float[panels * width * inner]);
  pack_panels(a, packed.get(), rows, inner);
  multiply_panels(packed.get(), b, c, rows, inner, cols);
}

#endif
