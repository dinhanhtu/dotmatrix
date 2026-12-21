/* SPDX-License-Identifier: MIT */
#include "../src/dotmatrix.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            failures++;                                                        \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);               \
            fprintf(stderr, __VA_ARGS__);                                      \
            fputc('\n', stderr);                                               \
        }                                                                      \
    } while (0)

static scene_t make_scene(int style, float time, int cols, int rows) {
    scene_t sc;
    scene_init(&sc, style);
    scene_resize(&sc, cols, rows);
    sc.time = time;
    return sc;
}

static int frames_equal(const cell_t *a, const cell_t *b, int n) {
    for (int i = 0; i < n; i++)
        if (!cell_eq(&a[i], &b[i]))
            return 0;
    return 1;
}

static void test_style_names(void) {
    CHECK(style_by_name("rain") == 2, "rain");
    CHECK(style_by_name("RAIN") == 2, "case-insensitive");
    CHECK(style_by_name("1") == 0 && style_by_name("13") == STYLE_COUNT - 1, "numbers are 1-based");
    CHECK(style_by_name("scope") == STYLE_COUNT - 1 && style_by_name("Fireflies") == 8, "new styles by name");
    CHECK(style_by_name("0") == -1 && style_by_name("14") == -1, "numbers out of range");
    CHECK(style_by_name("rainy") == -1 && style_by_name("") == -1, "unknown names");
}

static void test_field_ranges(void) {
    for (int s = 0; s < STYLE_COUNT; s++) {
        for (int step = 0; step < 40; step++) {
            scene_t sc = make_scene(s, step * 7.3f, 100, 30);
            sc.audio_level = (float)(step % 5) * 0.25f;
            for (int i = 0; i < 60; i++) {
                v3 f = style_field(s, &sc, (float)((i * 97) % 800), (float)((i * 53) % 480));
                CHECK(f.x >= 0.0f && f.x <= 1.0f, "style %d glow %f", s, f.x);
                CHECK(f.y >= 0.0f && f.y <= 0.6f, "style %d haze %f", s, f.y);
                CHECK(f.z >= -0.001f && f.z <= 1.001f, "style %d tint %f", s, f.z);
            }
        }
    }
}

static float total_glow(int style, float time, float level) {
    scene_t sc = make_scene(style, time, 100, 30);
    sc.audio_level = level;
    float sum = 0.0f;
    for (float y = 8.0f; y < sc.resy; y += CELL_H)
        for (float x = 8.0f; x < sc.resx; x += PITCH)
            sum += style_field(style, &sc, x, y).x;
    return sum;
}

static void test_motion_and_audio(void) {
    for (int s = 0; s < STYLE_COUNT; s++)
        CHECK(fabsf(total_glow(s, 5.0f, 0.0f) - total_glow(s, 9.0f, 0.0f)) > 0.01f, "style %d is static", s);
    for (int s = STYLE_CLASSIC + STYLE_NATURE; s < STYLE_COUNT; s++)
        CHECK(total_glow(s, 5.0f, 1.0f) > total_glow(s, 5.0f, 0.0f) * 1.05f, "style %d ignores audio level", s);
    for (int s = 0; s < STYLE_CLASSIC + STYLE_NATURE; s++)
        CHECK(total_glow(s, 5.0f, 1.0f) == total_glow(s, 5.0f, 0.0f), "style %d reacts to audio", s);
}

static float half_glow(int style, const scene_t *sc, int right) {
    float sum = 0.0f;
    for (float y = 8.0f; y < sc->resy; y += CELL_H)
        for (float x = right ? sc->resx / 2 : 0.0f; x < (right ? sc->resx : sc->resx / 2); x += PITCH)
            sum += style_field(style, sc, x, y).x;
    return sum;
}

static void test_spectrum(void) {
    float b[BANDS];
    CHECK(cava_parse("0;500;1000;\n", 12, b) == 3 && b[0] == 0.0f && b[1] == 0.5f && b[2] == 1.0f && b[3] == 0.0f,
          "cava frame parsed, missing bars are 0");
    CHECK(cava_parse("5000;1\n", 7, b) == 2 && b[0] == 1.0f, "values clamp to 1");
    const char two[] = "100;200\n300;400\n900;";
    CHECK(cava_parse(two, sizeof two - 1, b) == 2 && b[0] == 0.3f, "newest complete line wins, partial tail ignored");
    CHECK(cava_parse("100;200", 7, b) == 0, "no newline yet, no frame");

    scene_t sc = make_scene(STYLE_CLASSIC + STYLE_NATURE, 5.0f, 100, 30); /* equalizer */
    sc.has_bands = 1;
    for (int i = BANDS / 2; i < BANDS; i++)
        sc.bands[i] = 1.0f;
    CHECK(half_glow(sc.style_a, &sc, 1) > half_glow(sc.style_a, &sc, 0) * 1.5f, "equalizer follows loud bars on the right");
    for (int i = 0; i < BANDS; i++)
        sc.bands[i] = i < BANDS / 2 ? 1.0f : 0.0f;
    CHECK(half_glow(sc.style_a, &sc, 0) > half_glow(sc.style_a, &sc, 1) * 1.5f, "equalizer follows loud bars on the left");

    for (int s = STYLE_CLASSIC + STYLE_NATURE; s < STYLE_COUNT; s++) {
        scene_t q = make_scene(s, 5.0f, 100, 30), l = q;
        q.has_bands = l.has_bands = 1;
        for (int i = 0; i < BANDS; i++)
            l.bands[i] = 1.0f;
        float quiet = 0.0f, loud = 0.0f;
        for (float y = 8.0f; y < q.resy; y += CELL_H)
            for (float x = 8.0f; x < q.resx; x += PITCH) {
                v3 a = style_field(s, &q, x, y), c = style_field(s, &l, x, y);
                CHECK(c.x >= 0.0f && c.x <= 1.0f && c.y >= 0.0f && c.y <= 0.6f, "style %d out of range with spectrum", s);
                quiet += a.x;
                loud += c.x;
            }
        CHECK(loud != quiet, "style %d ignores the spectrum", s);
    }
}

static void test_rings(void) {
    scene_t sc = make_scene(0, 10.0f, 100, 30);
    float soft, wave;

    scene_rings(&sc, 400, 240, &soft, &wave);
    CHECK(soft == 0 && wave == 0, "no pulse fired yet");

    scene_fire(&sc, RING_SOFT, 400, 240);
    sc.time = 10.5f; /* ring front is at 460 px/s * 0.5 s = 230 px */
    scene_rings(&sc, 400 + 230, 240, &soft, &wave);
    CHECK(soft > 0.4f && wave == 0, "front of soft ring lit: %f", soft);
    scene_rings(&sc, 400, 240, &soft, &wave);
    CHECK(soft < 0.05f, "centre dark behind the front: %f", soft);
    scene_rings(&sc, 400 + 600, 240, &soft, &wave);
    CHECK(soft < 0.05f, "ahead of the front is dark: %f", soft);

    sc.time = 12.0f; /* older than its 1.5 s life */
    scene_rings(&sc, 400 + 690, 240, &soft, &wave);
    CHECK(soft == 0, "expired ring is gone");

    sc.time = 20.0f;
    scene_fire(&sc, RING_WAVE, 0, 0);
    sc.time = 20.2f; /* 2400 px/s * 0.2 s = 480 px */
    scene_rings(&sc, 480, 0, &soft, &wave);
    CHECK(wave > 0.4f && soft == 0, "wave kind reported separately: %f", wave);

    /* more pulses than slots reuse the oldest instead of overflowing */
    scene_t many = make_scene(0, 0, 10, 10);
    for (int i = 0; i < MAX_PULSES * 3; i++)
        scene_fire(&many, RING_SOFT, 10, 10);
    CHECK(many.next_pulse == 0, "slot index wraps");

    /* Culling far-away pulses must not change what a cell sees. */
    scene_t busy = make_scene(0, 5.0f, 100, 30);
    for (int k = 0; k < MAX_PULSES; k++) {
        scene_fire(&busy, k % 2 ? RING_WAVE : RING_SOFT, 80.0f + 90.0f * k, 60.0f + 40.0f * (k % 5));
        busy.pulses[k].t0 = busy.time - 0.17f * k;
    }
    float worst = 0.0f;
    for (int y = 0; y < 480; y += 7) {
        for (int x = 0; x < 800; x += 5) {
            float ref[2] = {0, 0};
            for (int k = 0; k < MAX_PULSES; k++) {
                const pulse_t *p = &busy.pulses[k];
                int w = p->kind == RING_WAVE;
                float age = busy.time - p->t0, life = w ? 0.9f : 1.5f, width = w ? 180.0f : 38.0f;
                if (age < 0.0f || age > life)
                    continue;
                float q = (hypotf(x - p->ox, y - p->oy) - age * (w ? 2400.0f : 460.0f)) / width;
                ref[w] += expf(-q * q) * (1.0f - age / life) * p->strength;
            }
            scene_rings(&busy, (float)x, (float)y, &soft, &wave);
            for (int w = 0; w < 2; w++) {
                float want = ref[w] > 1.0f ? 1.0f : ref[w], got = w ? wave : soft;
                worst = fmaxf(worst, fabsf(got - want));
            }
        }
    }
    CHECK(worst < 1e-5f, "culled rings match the full sum, worst error %g", worst);
}

static void test_render_determinism(void) {
    palette_t pal;
    CHECK(palette_preset("blue", &pal), "blue preset");
    enum { C = 60, R = 20 };
    cell_t a[C * R], b[C * R];

    scene_t sc = make_scene(3, 12.5f, C, R);
    render_frame(&sc, &pal, COLORS_TRUE, a, C, R);
    render_frame(&sc, &pal, COLORS_TRUE, b, C, R);
    CHECK(frames_equal(a, b, C * R), "same scene renders identically");

    scene_t s1 = make_scene(1, 5.0f, C, R), s2 = s1;
    s1.style_a = 0; s1.style_b = 4; s1.blend = 0.0f;
    s2.style_a = 4; s2.style_b = 4; s2.blend = 1.0f;
    scene_t ref = make_scene(0, 5.0f, C, R);
    render_frame(&s1, &pal, COLORS_TRUE, a, C, R);
    render_frame(&ref, &pal, COLORS_TRUE, b, C, R);
    CHECK(frames_equal(a, b, C * R), "blend 0 equals style_a");
    ref = make_scene(4, 5.0f, C, R);
    render_frame(&s2, &pal, COLORS_TRUE, a, C, R);
    render_frame(&ref, &pal, COLORS_TRUE, b, C, R);
    CHECK(frames_equal(a, b, C * R), "blend 1 equals style_b");

    /* square grid: dots only on even columns */
    render_set_grid(0);
    render_frame(&s2, &pal, COLORS_TRUE, a, C, R);
    int odd_dot = 0;
    for (int r = 0; r < R; r++)
        for (int c = 1; c < C; c += 2)
            odd_dot += a[r * C + c].glyph != GLYPH_SPACE;
    CHECK(odd_dot == 0, "odd columns stay blank");

    /* both cells of a dot pair share one haze */
    int split = 0;
    for (int r = 0; r < R; r++)
        for (int c = 0; c + 1 < C; c += 2)
            split += a[r * C + c].bg != a[r * C + c + 1].bg;
    CHECK(split == 0, "pair cells share the same haze");

    /* an odd width ends on a lone dot cell; every cell must still be written */
    enum { OC = 7 };
    cell_t odd[OC * R];
    memset(odd, 0xAB, sizeof odd);
    scene_t so = make_scene(3, 12.5f, OC, R);
    render_frame(&so, &pal, COLORS_TRUE, odd, OC, R);
    int stale = 0;
    for (int i = 0; i < OC * R; i++)
        stale += odd[i].bg == 0xABABABABu && odd[i].fg == 0xABABABABu;
    CHECK(stale == 0, "odd width: %d cells left unwritten", stale);

    /* hex grid: even rows have dots on even cols, odd rows on odd cols */
    render_set_grid(1);
    render_frame(&s1, &pal, COLORS_TRUE, a, C, R);
    int hex_bad = 0;
    for (int r = 0; r < R; r++)
        for (int c = 0; c < C; c++) {
            int expect_dot = (c & 1) == (r & 1);
            int is_dot = a[r * C + c].glyph != GLYPH_SPACE;
            hex_bad += is_dot != expect_dot;
        }
    CHECK(hex_bad == 0, "hex grid staggers dots on odd rows");
}

static void test_emit(void) {
    enum { C = 10, R = 4 };
    cell_t prev[C * R], cur[C * R];
    memset(prev, 0, sizeof prev);
    memset(cur, 0, sizeof cur);
    for (int i = 0; i < C * R; i++)
        prev[i].glyph = cur[i].glyph = GLYPH_SPACE;
    char *out = malloc(emit_capacity(C, R));

    CHECK(emit_diff(prev, cur, C, R, COLORS_TRUE, out) == 0, "identical frames write nothing");

    cur[2 * C + 4].glyph = 2;
    cur[2 * C + 4].fg = 0x102030;
    size_t n = emit_diff(prev, cur, C, R, COLORS_TRUE, out);
    out[n] = 0;
    CHECK(strstr(out, "\x1b[3;5H") != NULL, "cursor goes to row 3, col 5");
    CHECK(strstr(out, "\x1b[38;2;16;32;48m") != NULL, "truecolor foreground");
    CHECK(strstr(out, "\xe2\x88\x99") != NULL, "small dots: glyph 2 is the bullet operator");
    render_set_dots(1);
    n = emit_diff(prev, cur, C, R, COLORS_TRUE, out);
    out[n] = 0;
    CHECK(strstr(out, "\xe2\x80\xa2") != NULL, "large dots: glyph 2 is the bullet");
    render_set_dots(0);

    n = emit_diff(prev, cur, C, R, COLORS_NONE, out);
    out[n] = 0;
    CHECK(strstr(out, "\x1b[3;5H") != NULL && strchr(out, 'm') == NULL, "no SGR in colour-less mode");

    n = emit_diff(prev, cur, C, R, COLORS_256, out);
    out[n] = 0;
    CHECK(strstr(out, "\x1b[38;5;") != NULL, "256-colour foreground");

    n = emit_diff(NULL, cur, C, R, COLORS_NONE, out);
    CHECK(n >= (size_t)(C * R), "NULL prev writes every cell");

    n = emit_plain(cur, C, R, COLORS_NONE, out);
    int lines = 0;
    for (size_t i = 0; i < n; i++)
        lines += out[i] == '\n';
    CHECK(lines == R, "plain output has one line per row, got %d", lines);
    free(out);
}

static void test_colors(void) {
    CHECK(pack_color((v3){0, 0, 0}, COLORS_256) == 16, "black maps to the cube origin");
    CHECK(pack_color((v3){1, 1, 1}, COLORS_TRUE) == 0xf8f8f8, "truecolor is quantised");
    uint32_t grey = pack_color((v3){0.2f, 0.2f, 0.2f}, COLORS_256);
    CHECK(grey >= 232, "neutral dark grey picks the grey ramp, got %u", grey);
    uint32_t red = pack_color((v3){1, 0, 0}, COLORS_256);
    CHECK(red >= 16 && red < 232 && ((red - 16) / 36) == 5, "pure red picks a red cube entry, got %u", red);

    v3 c;
    CHECK(palette_parse_hex("ff8000", &c) && fabsf(c.x - 1.0f) < 1e-4f && fabsf(c.y - 128 / 255.0f) < 1e-4f, "parse hex");
    CHECK(palette_parse_hex("#00b0f0", &c), "leading #");
    CHECK(!palette_parse_hex("ff80", &c) && !palette_parse_hex("gg0000", &c) && !palette_parse_hex("ff800000", &c),
          "bad hex is rejected");
    palette_t p;
    CHECK(palette_preset("RED", &p) && !palette_preset("nope", &p), "presets");
    CHECK(palette_preset_index("blue") == 0 && palette_preset_index("nope") == -1, "preset index");
    CHECK(palette_preset_by_index(THEME_COUNT - 1, &p) && !palette_preset_by_index(THEME_COUNT, &p),
          "preset by index bounds");

    render_set_brightness(10.0f);
    CHECK(fabsf(render_get_brightness() - 2.0f) < 1e-4f, "brightness clamps high");
    render_set_brightness(0.1f);
    CHECK(fabsf(render_get_brightness() - 0.4f) < 1e-4f, "brightness clamps low");
    render_set_brightness(1.0f);
}

static void test_input(void) {
    event_t ev;
    CHECK(input_next("q", 1, &ev) == 1 && ev.type == EV_QUIT, "q quits");
    CHECK(input_next("\x1b", 1, &ev) == 1 && ev.type == EV_QUIT, "lone Esc quits");
    CHECK(input_next("3", 1, &ev) == 1 && ev.type == EV_STYLE && ev.arg == 2, "3 selects style index 2");
    CHECK(input_next("9", 1, &ev) == 1 && ev.type == EV_STYLE && ev.arg == 8, "9 selects style index 8");
    CHECK(input_next(" ", 1, &ev) == 1 && ev.type == EV_NEXT, "space is next");
    CHECK(input_next("d", 1, &ev) == 1 && ev.type == EV_DOTS, "d toggles dot size");
    CHECK(input_next("D", 1, &ev) == 1 && ev.type == EV_DOTS, "D toggles dot size");
    CHECK(input_next("t", 1, &ev) == 1 && ev.type == EV_THEME_NEXT, "t next theme");
    CHECK(input_next("T", 1, &ev) == 1 && ev.type == EV_THEME_PREV, "T prev theme");
    CHECK(input_next("r", 1, &ev) == 1 && ev.type == EV_AUTO_ROTATE, "r toggles auto-rotate");
    CHECK(input_next("0", 1, &ev) == 1 && ev.type == EV_RESET, "0 resets");
    CHECK(input_next("]", 1, &ev) == 1 && ev.type == EV_BRIGHTER, "] brighter");
    CHECK(input_next("[", 1, &ev) == 1 && ev.type == EV_DIMMER, "[ dimmer");
    CHECK(input_next("m", 1, &ev) == 1 && ev.type == EV_SOUND, "m toggles sound");
    CHECK(input_next("M", 1, &ev) == 1 && ev.type == EV_SOUND, "M toggles sound");
    CHECK(input_next("a", 1, &ev) == 1 && ev.type == EV_AUDIO, "a toggles audio");
    CHECK(input_next("A", 1, &ev) == 1 && ev.type == EV_AUDIO, "A toggles audio");
    CHECK(input_next("x", 1, &ev) == 1 && ev.type == EV_RING, "other keys ring");
    CHECK(input_next("\x01", 1, &ev) == 1 && ev.type == EV_NONE, "control bytes are ignored");

    const char *click = "\x1b[<0;10;5M";
    CHECK(input_next(click, strlen(click), &ev) == strlen(click) && ev.type == EV_CLICK && ev.x == 9 && ev.y == 4,
          "left click decodes to 0-based cell");
    const char *rel = "\x1b[<0;10;5m";
    CHECK(input_next(rel, strlen(rel), &ev) == strlen(rel) && ev.type == EV_NONE, "release is ignored");
    const char *wheel = "\x1b[<64;10;5M";
    CHECK(input_next(wheel, strlen(wheel), &ev) == strlen(wheel) && ev.type == EV_NONE, "wheel is ignored");
    const char *up = "\x1b[A";
    CHECK(input_next(up, 3, &ev) == 3 && ev.type == EV_NONE, "arrow key is one ignored sequence");

    /* a click followed by a key is two events */
    const char *two = "\x1b[<0;1;1Mq";
    size_t used = input_next(two, strlen(two), &ev);
    CHECK(ev.type == EV_CLICK && used == strlen(two) - 1, "mouse sequence stops before the next byte");
    CHECK(input_next(two + used, 1, &ev) == 1 && ev.type == EV_QUIT, "then q");
}

static void test_sound(void) {
    uint8_t buf[8192];
    for (int k = 0; k < SND_COUNT; k++) {
        size_t n = sound_build_wav((sound_kind)k, buf, sizeof buf);
        CHECK(n > 44, "wav built for kind %d", k);
        CHECK(memcmp(buf, "RIFF", 4) == 0 && memcmp(buf + 8, "WAVE", 4) == 0, "valid RIFF/WAVE header");
        int nonzero = 0;
        for (size_t i = 44; i < n; i++)
            nonzero |= buf[i] != 0;
        CHECK(nonzero, "wav pcm has audio");
    }
    CHECK(sound_build_wav(SND_RING, buf, 10) == 0, "rejects undersized buffer");
    CHECK(sound_build_wav((sound_kind)99, buf, sizeof buf) == 0, "rejects invalid kind");

    int16_t silence[64] = {0};
    int16_t tone[64];
    for (int i = 0; i < 64; i++)
        tone[i] = (i & 1) ? 16384 : -16384;
    CHECK(audio_rms_s16(silence, 64) == 0.0f, "silence rms is zero");
    CHECK(fabsf(audio_rms_s16(tone, 64) - 0.5f) < 0.01f, "half-scale square wave rms is 0.5");
}

int main(void) {
    test_style_names();
    test_motion_and_audio();
    test_field_ranges();
    test_spectrum();
    test_rings();
    test_render_determinism();
    test_emit();
    test_colors();
    test_input();
    test_sound();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("all checks passed");
    return 0;
}
