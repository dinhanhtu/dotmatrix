/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "fx.h"

/* Sparks leaving a bed of coals. Each column sends one spark up per pass,
 * but only some passes are used, so the pattern never repeats. */
static v3 embers(const scene_t *sc, float px, float py) {
    const float t = sc->time;
    const float fromb = sc->resy - py;
    float col = floorf(px / PITCH);
    float h1 = hash2(col, 3.0f), h2 = hash2(col, 11.0f);
    float len = sc->resy * 1.4f;
    float u = t * (55.0f + 95.0f * h1) + h2 * len;
    float cyc = floorf(u / len);
    float pos = u - cyc * len; /* 0 at the coals, len above the top */
    float behind = py - (sc->resy - pos);
    float spark = 0.0f;
    if (behind >= 0.0f && hash2(col, cyc + 5.0f) > 0.55f) {
        float tail = expf(-behind / (sc->resy * 0.10f)) * 0.7f + expf(-behind / (PITCH * 1.2f));
        spark = clampf(tail * (1.0f - pos / len), 0, 1);
    }
    float flick = 0.5f + 0.5f * sinf(t * (1.0f + 3.0f * h1) + h2 * 40.0f);
    float coal = expf(-fromb / (PITCH * 1.5f)) * (0.25f + 0.5f * flick * h2);
    float heat = 0.30f * expf(-fromb / (sc->resy * 0.35f)) * (0.75f + 0.25f * sinf(t * 0.7f + px / sc->resx * 6.0f));
    return mk(clampf(spark + coal, 0, 1), clampf(heat + 0.05f * spark, 0, 0.6f), spark > coal ? pos / len : 0.0f);
}

/* One layer of flakes on a scrolling grid. Brightness follows the distance to
 * the flake's cell centre, so a flake fades from one dot to the next instead of
 * jumping; the sway depends only on the row, which keeps each flake's identity. */
static float flakes(float t, float px, float py, float speed, float seed, float density, float sway) {
    float y = py / PITCH - t * speed / PITCH;
    float j = floorf(y);
    float x = px - sway * sinf(t * 0.45f + j * 1.7f + seed);
    float h = hash2(floorf(x / PITCH) + seed * 13.1f, j + seed * 7.3f);
    return h > 1.0f - density ? 1.0f - fabsf(2.0f * (y - j) - 1.0f) : 0.0f;
}

static v3 snow(const scene_t *sc, float px, float py) {
    const float t = sc->time;
    float far = 0.55f * flakes(t, px, py, 14.0f, 0.0f, 0.07f, 18.0f);
    float near = flakes(t, px, py, 32.0f, 1.0f, 0.04f, 40.0f);
    float drift = 0.10f * expf(-(sc->resy - py) / (PITCH * 3.0f));
    return mk(clampf(fmaxf(far, near), 0, 1), clampf(drift + 0.05f * (far + near), 0, 0.6f), near > far ? 1.0f : 0.0f);
}

#define FLIES 14

/* Fly positions depend only on time and screen size, not on the dot, so they
 * are worked out once per frame and reused for every dot. */
static struct { float t, rx, ry, x[FLIES], y[FLIES], b[FLIES], tint[FLIES]; } fly = {-1.0f, 0, 0, {0}, {0}, {0}, {0}};

static void fly_update(const scene_t *sc) {
    if (fly.t == sc->time && fly.rx == sc->resx && fly.ry == sc->resy)
        return;
    const float t = sc->time;
    for (int k = 0; k < FLIES; k++) {
        float h[6];
        for (int n = 0; n < 6; n++)
            h[n] = hash2((float)k, 1.0f + 5.0f * (float)n);
        float a = 0.12f + 0.18f * h[0], b = 0.12f + 0.18f * h[1];
        fly.x[k] = sc->resx * (0.5f + 0.30f * sinf(t * a + h[2] * 6.28f) + 0.14f * sinf(t * a * 2.7f + h[3] * 6.28f));
        fly.y[k] = sc->resy * (0.5f + 0.30f * sinf(t * b + h[4] * 6.28f) + 0.14f * sinf(t * b * 2.3f + h[5] * 6.28f));
        float s = 0.5f + 0.5f * sinf(t * (0.35f + 0.4f * h[0]) + h[1] * 40.0f);
        fly.b[k] = smoothstepf(0.35f, 0.9f, s);
        fly.tint[k] = h[2];
    }
    fly.t = t;
    fly.rx = sc->resx;
    fly.ry = sc->resy;
}

static v3 fireflies(const scene_t *sc, float px, float py) {
    fly_update(sc);
    float core = 0.0f, halo = 0.0f, tint = 0.0f;
    for (int k = 0; k < FLIES; k++) {
        float dx = px - fly.x[k], dy = py - fly.y[k];
        float d2 = dx * dx + dy * dy;
        if (d2 > 19600.0f) /* beyond 2 halo radii the halo is under 2% */
            continue;
        float w = fly.b[k] * expf(-d2 / 676.0f);
        core += w;
        tint += w * fly.tint[k];
        halo += fly.b[k] * expf(-d2 / 4900.0f);
    }
    return mk(clampf(core, 0, 1), clampf(0.35f * halo, 0, 0.6f), core > 0.001f ? tint / core : 0.5f);
}

/* Three swells travelling in alternating directions; each crest is bright foam
 * over a soft body of water that fades with depth. */
static v3 waves(const scene_t *sc, float px, float py) {
    const float t = sc->time;
    const float qx = px / sc->resx;
    float glow = 0.0f, haze = 0.0f, tint = 0.0f, wsum = 0.0f;
    float h = -1.0f;
    for (int k = 0; k < 3; k++) {
        float dir = (k & 1) ? -1.0f : 1.0f;
        float kx = 7.0f + 2.3f * (float)k, w = 0.35f + 0.08f * (float)k;
        float y = sc->resy * (0.42f + 0.17f * (float)k)
            + sc->resy * (0.05f + 0.01f * (float)k) * (sinf(qx * kx - dir * t * w)
            + 0.35f * sinf(qx * kx * 2.1f + dir * t * w * 1.3f + (float)k));
        float d = py - y;
        float e = d / (PITCH * 0.9f);
        float crest = 0.0f, body = 0.0f;
        if (fabsf(e) < 3.0f) { /* beyond 3 widths the crest is under 0.01% */
            if (h < 0.0f)
                h = hash2(floorf(px / PITCH), floorf(py / PITCH));
            crest = expf(-e * e) * (0.7f + 0.3f * sinf(t * 2.0f + h * 30.0f));
        }
        if (d > 0.0f && d < sc->resy * 0.7f)
            body = 0.12f * expf(-d / (sc->resy * 0.14f));
        glow += crest * (0.85f - 0.12f * (float)k);
        haze += body + 0.05f * crest;
        tint += (float)k * 0.5f * (crest + body);
        wsum += crest + body;
    }
    return mk(clampf(glow, 0, 1), clampf(haze, 0, 0.6f), wsum > 0.001f ? clampf(tint / wsum, 0, 1) : 0.0f);
}

v3 nature_field(int which, const scene_t *sc, float px, float py) {
    switch (which) {
    case 0: return embers(sc, px, py);
    case 1: return snow(sc, px, py);
    case 2: return fireflies(sc, px, py);
    default: return waves(sc, px, py);
    }
}
