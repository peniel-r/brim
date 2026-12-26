// Clay 0.14, unchanged, with double instead of float. Its grow and shrink loops end only when what
// is left to share is below 0.01 or no box can take more. With floats, a share smaller than half
// the spacing of floats near a box's size changes nothing, so the loop never ends and the bar
// freezes: 300 boxes of 1000 in a narrow panel, or 400 small boxes beside a long text, are enough.
// With doubles that would take sizes near 10^11, far beyond what a panel can hold.
//
// A macro may hide a keyword only where no standard header is included after it, so everything
// clay.h includes comes first. Like the libraries in vendor/, this header is on an -isystem path,
// because brim's own code must not hide keywords.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#if !defined(CLAY_DISABLE_SIMD) && (defined(__x86_64__) || defined(_M_X64) || defined(_M_AMD64))
#include <emmintrin.h>
#elif !defined(CLAY_DISABLE_SIMD) && defined(__aarch64__)
#include <arm_neon.h>
#endif

#define float double
#include "clay.h"
#undef float
