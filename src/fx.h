/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#ifndef DOTMATRIX_FX_H
#define DOTMATRIX_FX_H

#include <math.h>

#include "dotmatrix.h"

static inline v3 mk(float x, float y, float z) { return (v3){x, y, z}; }
static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline float fractf(float x) { return x - floorf(x); }

static inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static inline float hash2(float x, float y) { return fractf(sinf(x * 127.1f + y * 311.7f) * 43758.5453f); }

/* No overflow/underflow guard like hypotf has: the inputs are screen coordinates. */
static inline float dist(float dx, float dy) { return sqrtf(dx * dx + dy * dy); }

#endif
