/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "fx.h"

#include <string.h>

/* With cava installed the scene carries a real spectrum (has_bands) and these
 * styles draw it. Without it the audio input only gives loudness and beats, so
 * the shapes are synthesised and just scale with how loud the sound is. A slow
 * breathing term keeps them alive when nothing is playing. */
static float level(const scene_t *sc) {
    float idle = 0.5f + 0.5f * sinf(sc->time * 0.8f);
    return clampf(sc->audio_level + 0.15f * idle * (1.0f - sc->audio_level), 0, 1);
}

static v3 equalizer(const scene_t *sc, float px, float py) {
    const float t = sc->time;
    float col = floorf(px / PITCH);
    if (((int)col) & 1) /* a dot of gap between bars */
        return mk(0, 0, 0);
    float h = hash2(col, 2.0f);
    float idle = 0.05f + 0.08f * (0.5f + 0.5f * sinf(t * 0.5f + col * 0.4f));
    float drive;
    if (sc->has_bands) {
        drive = 0.9f * band_at(sc, px / sc->resx) * (0.92f + 0.16f * h);
    } else {
        float band = 0.5f + 0.5f * sinf(t * (2.2f + 3.5f * h) + h * 50.0f);
        float tilt = 1.0f - 0.5f * px / sc->resx; /* bass carries more energy */
        drive = 0.85f * level(sc) * (0.25f + 0.75f * band) * tilt;
    }
    float height = clampf(idle + drive, 0, 0.95f);
    float yb = (sc->resy - py) / sc->resy;
    float fill = 1.0f - smoothstepf(height - 0.03f, height, yb);
    float e = (yb - height) / 0.04f;
    float cap = expf(-e * e);
    return mk(clampf(fill * 0.6f + cap, 0, 1), 0.12f * fill + 0.10f * cap, clampf(yb / fmaxf(height, 0.05f), 0, 1));
}

static v3 pulse(const scene_t *sc, float px, float py) {
    float L = level(sc), core_l = L;
    if (sc->has_bands) { /* bass swells the core, the rest drives the rings */
        core_l = clampf(band_mean(sc, 0, 4) * 1.2f, 0, 1);
        L = clampf(band_mean(sc, 4, BANDS) * 2.0f, 0, 1);
    }
    float d = dist(px - sc->resx * 0.5f, py - sc->resy * 0.5f);
    float maxr = dist(sc->resx * 0.5f, sc->resy * 0.5f);
    float r0 = 40.0f + 0.25f * sc->resy * core_l;
    float core = expf(-(d * d) / (r0 * r0));
    float ring = 0.5f + 0.5f * cosf(6.2831853f * (d / 150.0f - sc->time * 0.35f));
    ring *= ring;
    ring *= ring;
    float fade = 1.0f - smoothstepf(0.55f * maxr, maxr, d);
    float rings = ring * (0.25f + 0.75f * L) * fade;
    return mk(clampf(core * 0.9f + rings, 0, 1), clampf(0.3f * core + 0.1f * rings, 0, 0.6f), clampf(d / maxr, 0, 1));
}

static float trace(float t, float qx) {
    return 0.55f * sinf(qx * 22.0f + t * 3.1f) + 0.3f * sinf(qx * 47.0f - t * 4.3f) + 0.4f * sinf(qx * 9.0f + t * 1.2f);
}

/* Six sine components, one per group of four bars: each drawn at the strength
 * its part of the spectrum has right now. */
static float trace_bands(const scene_t *sc, float t, float qx) {
    float sum = 0.0f;
    for (int k = 0; k < 6; k++) {
        float g = band_mean(sc, 4 * k, 4 * k + 4);
        sum += g * sinf(qx * (6.0f + 11.0f * (float)k) + t * (1.5f + 0.8f * (float)k) + 1.7f * (float)k);
    }
    return clampf(sum / 2.0f, -1.0f, 1.0f);
}

/* Every dot in a column shares this line height, and the spectrum version is
 * costly, so keep the columns of the current frame. The key is exact: a changed
 * time, width or spectrum starts over. */
#define TRACE_COLS 512
static struct {
    float time, resx, resy, bands[BANDS];
    unsigned char have[TRACE_COLS];
    float y1[TRACE_COLS], y2[TRACE_COLS];
} cache;

static void spectrum_trace(const scene_t *sc, float px, float qx, float *y1, float *y2) {
    int col = (int)(px / PITCH);
    int cached = col >= 0 && col < TRACE_COLS;
    if (cached) {
        if (cache.time != sc->time || cache.resx != sc->resx || cache.resy != sc->resy || memcmp(cache.bands, sc->bands, sizeof cache.bands)) {
            cache.time = sc->time;
            cache.resx = sc->resx;
            cache.resy = sc->resy;
            memcpy(cache.bands, sc->bands, sizeof cache.bands);
            memset(cache.have, 0, sizeof cache.have);
        }
        if (cache.have[col]) {
            *y1 = cache.y1[col];
            *y2 = cache.y2[col];
            return;
        }
    }
    float t = sc->time, env = sc->resy * sinf(3.1415927f * qx);
    *y1 = env * (0.03f * trace(t, qx) + 0.38f * trace_bands(sc, t, qx));
    *y2 = 0.8f * env * (0.03f * trace(t - 0.18f, qx) + 0.38f * trace_bands(sc, t - 0.18f, qx));
    if (cached) {
        cache.have[col] = 1;
        cache.y1[col] = *y1;
        cache.y2[col] = *y2;
    }
}

/* An oscilloscope line with a fainter afterimage of itself 0.18 s ago. */
static v3 scope(const scene_t *sc, float px, float py) {
    const float t = sc->time, L = level(sc);
    float qx = px / sc->resx;
    float my = sc->resy * 0.5f;
    float amp = sc->resy * (0.04f + 0.34f * L) * sinf(3.1415927f * qx) / 1.25f;
    float y1 = amp * trace(t, qx), y2 = 0.8f * amp * trace(t - 0.18f, qx);
    if (sc->has_bands)
        spectrum_trace(sc, px, qx, &y1, &y2);
    float d = py - (my + y1);
    float d2 = py - (my + y2);
    float e = d / (PITCH * 0.85f), e2 = d2 / (PITCH * 0.85f), ea = (py - my) / (PITCH * 0.7f);
    float glow = expf(-e * e) + 0.4f * expf(-e2 * e2) + 0.12f * expf(-ea * ea);
    float e3 = d / (sc->resy * 0.12f);
    return mk(clampf(glow, 0, 1), clampf(0.25f * expf(-e3 * e3) * (0.4f + 0.6f * L), 0, 0.6f),
              0.5f + 0.5f * sinf(qx * 5.0f + t * 0.5f));
}

v3 music_field(int which, const scene_t *sc, float px, float py) {
    switch (which) {
    case 0: return equalizer(sc, px, py);
    case 1: return pulse(sc, px, py);
    default: return scope(sc, px, py);
    }
}
