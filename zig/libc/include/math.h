/* Minimal <math.h> for the Zig package, used when the game does not link a
 * libc. The bodies come from compiler_rt (sinf, floorf). */
#ifndef PDA_SHIM_MATH_H
#define PDA_SHIM_MATH_H

#include <stddef.h>

float sinf(float x);
float floorf(float x);

/* Only for the static inline note helpers of pd_api_sound.h, which the
 * library never calls, so nothing references these and no body is needed. */
float powf(float x, float y);
float log2f(float x);

#endif
