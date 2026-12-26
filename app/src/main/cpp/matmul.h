#pragma once

#include <cstddef>

// Computes c = a * b for dense, row-major matrices. a is rows x inner, b is
// inner x cols and c is rows x cols. c must not overlap a or b.
using MatmulFn = void(const float* a, const float* b, float* c, size_t rows,
                      size_t inner, size_t cols);

// Uses the fastest implementation that this CPU supports.
MatmulFn matmul;

// The implementations matmul() picks from. Call these directly only to test or
// benchmark them.
MatmulFn matmul_portable;
#if defined(__aarch64__)
MatmulFn matmul_neon;
// Crashes unless cpu_has_sme2().
MatmulFn matmul_sme2;
#endif

bool cpu_has_sme2();
