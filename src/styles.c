/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "dotmatrix.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const char *const style_names[STYLE_COUNT] = {
    "aurora", "ripple", "rain", "plasma", "stars", "radar",
};

int style_by_name(const char *s) {
    char *end;
    long n = strtol(s, &end, 10);
    if (*s && !*end)
        return n >= 1 && n <= STYLE_COUNT ? (int)n - 1 : -1;
    for (int i = 0; i < STYLE_COUNT; i++) {
        const char *a = s, *b = style_names[i];
        while (*a && *b && tolower((unsigned char)*a) == *b) { a++; b++; }
        if (!*a && !*b)
            return i;
    }
    return -1;
}

static v3 mk(float x, float y, float z) { return (v3){x, y, z}; }
static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static float fractf(float x) { return x - floorf(x); }

static float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float hash2(float x, float y) { return fractf(sinf(x * 127.1f + y * 311.7f) * 43758.5453f); }

/* No overflow/underflow guard like hypotf has: the inputs are screen coordinates. */
static float dist(float dx, float dy) { return sqrtf(dx * dx + dy * dy); }

static float ribbon(float t, float qx, float qy, float y0, float amp, float k, float speed, float width) {
    float centre = y0 + amp * sinf(qx * k + t * speed) + 0.4f * amp * sinf(qx * k * 2.3f - t * speed * 1.7f);
    float d = (qy - centre) / width;
    return expf(-d * d);
}

v3 style_field(int style, const scene_t *sc, float px, float py) {
    const float t = sc->time;
    const float qx = px / sc->resx, qy = py / sc->resy;
    const float mx = sc->resx * 0.5f, my = sc->resy * 0.5f;

    switch (style) {
    case 0: { /* aurora: two slow ribbons */
        float m1 = 0.55f + 0.45f * sinf(qx * 2.1f + t * 0.21f);
        float m2 = 0.55f + 0.45f * sinf(qx * 1.7f - t * 0.17f + 2.0f);
        float a1 = ribbon(t, qx, qy, 0.36f, 0.12f, 3.0f, 0.17f, 0.13f) * m1;
        float a2 = ribbon(t, qx, qy, 0.64f, 0.10f, 2.4f, -0.13f, 0.16f) * m2;
        float a = a1 + a2;
        return mk(clampf(a, 0, 1), 0.26f * a, a2 / fmaxf(a, 0.001f));
    }
    case 1: { /* ripple: rings travelling from the centre to the rim */
        float d = dist(px - mx, py - my);
        float maxr = dist(mx, my);
        float u = fractf((t * 150.0f - d) / 380.0f);
        float g = expf(-u * 5.0f);
        g *= 0.3f + 0.7f * smoothstepf(90.0f, 280.0f, d);
        g *= 1.0f - smoothstepf(0.65f * maxr, 1.02f * maxr, d);
        return mk(g, 0.04f * g, 0);
    }
    case 2: { /* rain: columns of falling dots with fading tails */
        float c = floorf(px / PITCH);
        float h1 = hash2(c, 1.0f), h2 = hash2(c, 7.0f);
        float len = sc->resy * 1.5f;
        float head = fmodf(t * (110.0f + 230.0f * h1) + h2 * len, len);
        float dist = head - py;
        if (dist < 0.0f)
            dist += len;
        float tail = expf(-dist / (sc->resy * (0.10f + 0.12f * h1)));
        float tip = expf(-dist / (PITCH * 1.5f));
        float g = clampf(tail * 0.8f + tip, 0, 1) * (h2 >= 0.25f ? 1.0f : 0.0f);
        return mk(g, 0.05f * g, h1 >= 0.72f ? 1.0f : 0.0f);
    }
    case 3: { /* plasma: interfering sine waves */
        float d = dist(px - mx, py - my);
        float v = sinf(px * 0.010f + t * 0.6f) + sinf(py * 0.012f - t * 0.5f)
            + sinf((px + py) * 0.008f + t * 0.4f) + sinf(d * 0.015f - t * 0.7f);
        float n = v * 0.125f + 0.5f;
        return mk(clampf(n * n * 2.4f, 0, 1), 0.24f * n * n, 0.5f + 0.5f * sinf(v * 1.5f));
    }
    case 4: { /* stars: dots twinkling on their own clocks */
        float h = hash2(floorf(px / PITCH), floorf(py / PITCH));
        float s = 0.5f + 0.5f * sinf(t * (0.4f + 1.6f * h) + h * 40.0f);
        float s2 = s * s, s4 = s2 * s2, s5 = s4 * s;
        float tw = s5 * s5; /* s^10 without powf */
        return mk(h >= 0.55f ? tw : 0.0f, 0, h >= 0.93f ? 1.0f : 0.0f);
    }
    default: { /* radar: a sweeping beam over faint range rings */
        float d = dist(px - mx, py - my);
        float r = 0.48f * sc->resy;
        float ang = atan2f(py - my, px - mx);
        float sweep = fractf(ang / 6.2831853f - t * 0.10f);
        float gate = 1.0f - smoothstepf(0.9f * r, r, d);
        float beam = expf(-sweep * 7.0f) * gate;
        float rings = smoothstepf(0.88f, 1.0f, fractf(d / 180.0f)) * (d < r ? 1.0f : 0.0f) * 0.45f;
        return mk(clampf(beam + rings, 0, 1), 0.14f * beam, 0);
    }
    }
}

void scene_init(scene_t *sc, int style) {
    memset(sc, 0, sizeof *sc);
    sc->style_a = sc->style_b = style;
    sc->blend = 1.0f;
    for (int i = 0; i < MAX_PULSES; i++)
        sc->pulses[i].t0 = -1000.0f;
}

void scene_resize(scene_t *sc, int cols, int rows) {
    sc->resx = cols * CELL_W;
    sc->resy = rows * CELL_H;
}

void scene_fire(scene_t *sc, ring_kind kind, float ox, float oy) {
    pulse_t *p = &sc->pulses[sc->next_pulse];
    p->t0 = sc->time;
    p->strength = kind == RING_SOFT ? 0.85f : 1.0f;
    p->ox = ox;
    p->oy = oy;
    p->kind = kind;
    sc->next_pulse = (sc->next_pulse + 1) % MAX_PULSES;
}

void scene_rings(const scene_t *sc, float px, float py, float *soft, float *wave) {
    float acc[2] = {0, 0};
    for (int i = 0; i < MAX_PULSES; i++) {
        const pulse_t *p = &sc->pulses[i];
        float age = sc->time - p->t0;
        if (age < 0.0f)
            continue;
        int wavey = p->kind == RING_WAVE;
        float speed = wavey ? 2400.0f : 460.0f;
        float life = wavey ? 0.9f : 1.5f;
        float width = wavey ? 180.0f : 38.0f;
        if (age > life)
            continue;
        float dx = px - p->ox, dy = py - p->oy;
        float x = (dist(dx, dy) - age * speed) / width;
        /* exp(-16) ~ 1e-7: below one 8-bit colour step, so skip the expf. */
        if (x > 4.0f || x < -4.0f)
            continue;
        acc[wavey] += expf(-x * x) * (1.0f - age / life) * p->strength;
    }
    *soft = clampf(acc[0], 0, 1);
    *wave = clampf(acc[1], 0, 1);
}
