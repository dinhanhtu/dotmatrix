/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "dotmatrix.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

static v3 mixv(v3 a, v3 b, float t) {
    return (v3){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

/* ---- palettes ---------------------------------------------------------- */

int palette_parse_hex(const char *s, v3 *out) {
    if (*s == '#')
        s++;
    if (strlen(s) != 6)
        return 0;
    unsigned v;
    char junk;
    if (sscanf(s, "%6x%c", &v, &junk) != 1)
        return 0;
    *out = (v3){((v >> 16) & 255) / 255.0f, ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f};
    return 1;
}

static const struct { const char *name, *accent, *dim; } PRESETS[THEME_COUNT] = {
    {"blue", "00b0f0", "1a3850"}, {"red", "ff7a3d", "3a201c"},
    {"green", "3ddc84", "17402a"}, {"violet", "b48cff", "2e2350"},
    {"amber", "ffb000", "40300a"}, {"mono", "e0e0e0", "3a3a3a"},
};

int palette_preset_index(const char *name) {
    for (int i = 0; i < THEME_COUNT; i++) {
        if (strcasecmp(name, PRESETS[i].name) == 0)
            return i;
    }
    return -1;
}

int palette_preset_by_index(int idx, palette_t *out) {
    if (idx < 0 || idx >= THEME_COUNT)
        return 0;
    palette_parse_hex(PRESETS[idx].accent, &out->accent);
    palette_parse_hex(PRESETS[idx].dim, &out->dim);
    return 1;
}

int palette_preset(const char *name, palette_t *out) {
    return palette_preset_by_index(palette_preset_index(name), out);
}

/* ---- colour packing ---------------------------------------------------- */

static unsigned quant8(float v) {
    int i = (int)(clampf(v, 0, 1) * 255.0f + 4.0f);
    return (unsigned)(i > 255 ? 248 : (i & ~7));
}

static int cube_level(int v) { return v == 0 ? 0 : 55 + 40 * v; }

static int dist2(int r1, int g1, int b1, int r2, int g2, int b2) {
    return (r1 - r2) * (r1 - r2) + (g1 - g2) * (g1 - g2) + (b1 - b2) * (b1 - b2);
}

/* Nearest xterm-256 entry, comparing the 6x6x6 cube against the grey ramp. */
static uint32_t nearest_256(unsigned r, unsigned g, unsigned b) {
    const int in[3] = {(int)r, (int)g, (int)b};
    int ci[3];
    for (int k = 0; k < 3; k++) {
        int best = 0, bd = 1 << 30;
        for (int i = 0; i < 6; i++) {
            int d = abs(in[k] - cube_level(i));
            if (d < bd) { bd = d; best = i; }
        }
        ci[k] = best;
    }
    int cube_d = dist2(in[0], in[1], in[2], cube_level(ci[0]), cube_level(ci[1]), cube_level(ci[2]));

    int gi = 0, gd = 1 << 30;
    for (int i = 0; i < 24; i++) {
        int lv = 8 + 10 * i;
        int d = dist2(in[0], in[1], in[2], lv, lv, lv);
        if (d < gd) { gd = d; gi = i; }
    }
    if (gd < cube_d)
        return 232u + (unsigned)gi;
    return 16u + 36u * (unsigned)ci[0] + 6u * (unsigned)ci[1] + (unsigned)ci[2];
}

uint32_t pack_color(v3 c, color_mode mode) {
    unsigned r = quant8(c.x), g = quant8(c.y), b = quant8(c.z);
    if (mode == COLORS_NONE)
        return 0;
    if (mode == COLORS_256)
        return nearest_256(r, g, b);
    return (r << 16) | (g << 8) | b;
}

/* ---- frame ------------------------------------------------------------- */

static float dot_brightness = 1.0f;
static int grid_hex = 1;

static v3 styled(const scene_t *sc, float px, float py) {
    if (sc->blend < 0.001f)
        return style_field(sc->style_a, sc, px, py);
    if (sc->blend > 0.999f)
        return style_field(sc->style_b, sc, px, py);
    return mixv(style_field(sc->style_a, sc, px, py), style_field(sc->style_b, sc, px, py), sc->blend);
}

void render_frame(const scene_t *sc, const palette_t *pal, color_mode mode,
                  cell_t *cells, int cols, int rows) {
    const v3 accent = pal->accent;
    const v3 second = {accent.x * 0.5f + accent.y * 0.5f, accent.y * 0.5f + accent.z * 0.5f,
                       accent.z * 0.5f + accent.x * 0.5f};
    const v3 flash = {0.85f, 0.96f, 1.0f};

    /* The dot sits on the boundary between the two columns of a pair, so one
     * field sample serves the dot and the haze behind both cells. In hex mode,
     * odd rows shift by one column so dots form a staggered grid. */
    for (int r = 0; r < rows; r++) {
        float py = (r + 0.5f) * CELL_H;
        int start = (grid_hex && (r & 1)) ? 1 : 0;
        if (start && cols > 0) {
            float soft, wave;
            scene_rings(sc, 0.5f * CELL_W, py, &soft, &wave);
            v3 f = styled(sc, 0.5f * CELL_W, py);
            float ha = clampf(f.y + 0.22f * (soft + wave), 0, 0.6f);
            v3 haze = mixv(mixv(accent, second, f.z), flash, wave > soft ? 0.6f : 0.0f);
            cells[(size_t)r * cols].bg = pack_color((v3){haze.x * ha, haze.y * ha, haze.z * ha}, mode);
            cells[(size_t)r * cols].fg = 0;
            cells[(size_t)r * cols].glyph = GLYPH_SPACE;
        }
        for (int c = start; c < cols; c += 2) {
            cell_t *ce = &cells[(size_t)r * cols + c];
            float dx = (c + 1) * CELL_W;

            float soft, wave;
            scene_rings(sc, dx, py, &soft, &wave);
            v3 f = styled(sc, dx, py);

            float ha = clampf(f.y + 0.22f * (soft + wave), 0, 0.6f);
            v3 haze = mixv(mixv(accent, second, f.z), flash, wave > soft ? 0.6f : 0.0f);
            uint32_t bg = pack_color((v3){haze.x * ha, haze.y * ha, haze.z * ha}, mode);

            float glow = clampf(f.x, 0, 1);
            float lit = clampf(glow + soft + wave, 0, 1);
            v3 col = mixv(pal->dim, mixv(accent, second, f.z), glow);
            col = mixv(col, accent, soft);
            col = mixv(col, flash, wave);
            col = mixv(col, (v3){1.0f, 1.0f, 1.0f}, glow * glow * 0.28f);
            float a = (0.80f + 0.20f * lit) * dot_brightness;
            ce->bg = bg;
            ce->fg = pack_color((v3){col.x * a, col.y * a, col.z * a}, mode);
            ce->glyph = lit < 0.12f ? 0 : lit < 0.4f ? 1 : lit < 0.8f ? 2 : 3;

            if (c + 1 < cols) {
                ce[1].bg = bg;
                ce[1].fg = 0;
                ce[1].glyph = GLYPH_SPACE;
            }
        }
    }
}

/* ---- output ------------------------------------------------------------ */

/* Brightness steps. Size comes from the glyph; "small" uses only the two tiny
 * dots, so brightness is carried by colour alone. */
static const char *const GLYPHS[2][GLYPH_COUNT] = {
    {"\xc2\xb7", "\xe2\x88\x99", "\xe2\x88\x99", "\xe2\x88\x99"}, /* · ∙ ∙ ∙ */
    {"\xc2\xb7", "\xe2\x88\x99", "\xe2\x80\xa2", "\xe2\x80\xa2"}, /* · ∙ • • */
};
static int dots_large;

void render_set_dots(int large) { dots_large = large != 0; }
int render_get_dots(void) { return dots_large; }
void render_set_grid(int hex) { grid_hex = hex != 0; }
int render_get_grid(void) { return grid_hex; }
void render_set_brightness(float b) { dot_brightness = clampf(b, 0.4f, 2.0f); }
float render_get_brightness(void) { return dot_brightness; }

/* Every cell: cursor move (<=14) + bg (<=19) + fg (<=19) + glyph (3). */
size_t emit_capacity(int cols, int rows) {
    return (size_t)cols * (size_t)rows * 64 + 64;
}

static size_t put_color(char *out, int fg, uint32_t c, color_mode mode) {
    if (mode == COLORS_TRUE)
        return (size_t)sprintf(out, "\x1b[%d;2;%u;%u;%um", fg ? 38 : 48, (c >> 16) & 255, (c >> 8) & 255, c & 255);
    if (mode == COLORS_256)
        return (size_t)sprintf(out, "\x1b[%d;5;%um", fg ? 38 : 48, c);
    return 0;
}

static size_t put_glyph(char *out, const cell_t *c) {
    if (c->glyph == GLYPH_SPACE) {
        out[0] = ' ';
        return 1;
    }
    const char *g = GLYPHS[dots_large][c->glyph];
    size_t n = strlen(g);
    memcpy(out, g, n);
    return n;
}

size_t emit_diff(const cell_t *prev, const cell_t *cur, int cols, int rows, color_mode mode, char *out) {
    size_t n = 0;
    int lr = -1, lc = -2;
    uint32_t bg = 0, fg = 0;
    int have_bg = 0, have_fg = 0;

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            const cell_t *a = &cur[(size_t)r * cols + c];
            if (prev && cell_eq(a, &prev[(size_t)r * cols + c]))
                continue;
            if (r != lr || c != lc + 1)
                n += (size_t)sprintf(out + n, "\x1b[%d;%dH", r + 1, c + 1);
            if (mode != COLORS_NONE && (!have_bg || a->bg != bg)) {
                n += put_color(out + n, 0, a->bg, mode);
                bg = a->bg;
                have_bg = 1;
            }
            if (mode != COLORS_NONE && a->glyph != GLYPH_SPACE && (!have_fg || a->fg != fg)) {
                n += put_color(out + n, 1, a->fg, mode);
                fg = a->fg;
                have_fg = 1;
            }
            n += put_glyph(out + n, a);
            lr = r;
            lc = c;
        }
    }
    return n;
}

size_t emit_plain(const cell_t *cur, int cols, int rows, color_mode mode, char *out) {
    size_t n = 0;
    uint32_t bg = 0, fg = 0;
    int have_bg = 0, have_fg = 0;

    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            const cell_t *a = &cur[(size_t)r * cols + c];
            if (mode != COLORS_NONE && (!have_bg || a->bg != bg)) {
                n += put_color(out + n, 0, a->bg, mode);
                bg = a->bg;
                have_bg = 1;
            }
            if (mode != COLORS_NONE && a->glyph != GLYPH_SPACE && (!have_fg || a->fg != fg)) {
                n += put_color(out + n, 1, a->fg, mode);
                fg = a->fg;
                have_fg = 1;
            }
            n += put_glyph(out + n, a);
        }
        if (mode != COLORS_NONE)
            n += (size_t)sprintf(out + n, "\x1b[0m");
        have_bg = have_fg = 0;
        out[n++] = '\n';
    }
    return n;
}
