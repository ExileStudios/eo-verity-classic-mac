// Included before every unit of the classic Mac build (CMakeLists.txt): what Retro68's C++ library leaves out that
// Verity's sources use. Each gap is recorded in docs/DEVIATIONS.md ("The C++ library").
#pragma once

#ifdef __cplusplus
#include <cmath>
#include <math.h>

// newlib declares C99's math functions, but libstdc++ was built without its C99 math support, so <cmath> does not
// bring them into std. The same functions, under the names Verity's sources call.
namespace std {
using ::cbrt;
using ::copysign;
using ::exp2;
using ::exp2f;
using ::expm1;
using ::fma;
using ::fmax;
using ::fmin;
using ::llrint;
using ::llround;
using ::log1p;
using ::log2;
using ::log2f;
using ::lrint;
using ::lround;
using ::nearbyint;
using ::remainder;
using ::rint;
using ::round;
using ::roundf;
using ::trunc;
using ::truncf;
} // namespace std

// thread_local needs a thread pointer (__m68k_read_tp) that a classic Mac program has no runtime for. The program
// has one thread, so a thread-local variable is the same as a static one: the two uses are compat/core's
// BorlandRandom.cpp state (in an unnamed namespace) and platform/src/gfx/Blit.cpp's scratch columns (in a function).
#define thread_local static
#endif
