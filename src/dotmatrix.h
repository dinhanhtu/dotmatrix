/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#ifndef DOTMATRIX_H
#define DOTMATRIX_H

#include <stddef.h>
#include <stdint.h>

#define DM_VERSION "0.4.0"

/* Styles 0..5 are the classic ones in styles.c, then natural and music-reactive. */
#define STYLE_CLASSIC 6
#define STYLE_NATURE 4
#define STYLE_MUSIC 3
#define STYLE_COUNT (STYLE_CLASSIC + STYLE_NATURE + STYLE_MUSIC)
#define THEME_COUNT 6
#define MAX_PULSES 8

/* Virtual pixel space: one terminal column is 8 px wide, one row 16 px tall,
 * and a dot sits every PITCH px, i.e. every second column. */
#define CELL_W 8.0f
#define CELL_H 16.0f
#define PITCH 16.0f

#define FADE_SEC 3.0f

typedef struct { float x, y, z; } v3;

typedef enum { RING_SOFT = 0, RING_WAVE = 1 } ring_kind;

typedef struct {
    float t0;       /* scene time the ring was fired */
    float strength; /* 0..1 */
    float ox, oy;   /* origin, virtual px */
    int kind;       /* ring_kind */
} pulse_t;

#define BANDS 24

typedef struct {
    float time;           /* seconds, already scaled by the speed setting */
    float resx, resy;     /* virtual px */
    int style_a, style_b; /* style being faded out / in */
    float blend;          /* 0 = all style_a, 1 = all style_b */
    float audio_level;    /* 0..1 speaker energy when audio-reactive is on */
    float bands[BANDS];   /* 0..1 spectrum, bass first; valid only when has_bands */
    int has_bands;
    pulse_t pulses[MAX_PULSES];
    int next_pulse;
} scene_t;

typedef enum { COLORS_NONE, COLORS_256, COLORS_TRUE } color_mode;

typedef struct { v3 accent, dim; } palette_t;

#define GLYPH_SPACE 255
#define GLYPH_COUNT 4

typedef struct {
    uint32_t fg, bg; /* packed by pack_color() for the active color_mode */
    uint8_t glyph;   /* 0..GLYPH_COUNT-1, or GLYPH_SPACE */
} cell_t;

/* Field-wise on purpose: the struct has padding, so memcmp would be unreliable. */
static inline int cell_eq(const cell_t *a, const cell_t *b) {
    return a->fg == b->fg && a->bg == b->bg && a->glyph == b->glyph;
}

/* styles.c */
extern const char *const style_names[STYLE_COUNT];
int style_by_name(const char *s); /* name or 1-based number; -1 if unknown */
/* (glow, haze, tint), each 0..1, of one style at a virtual-px position. */
v3 style_field(int style, const scene_t *sc, float px, float py);
/* fx_nature.c, fx_music.c: field of the which-th style of the group. */
v3 nature_field(int which, const scene_t *sc, float px, float py);
v3 music_field(int which, const scene_t *sc, float px, float py);
void scene_init(scene_t *sc, int style);
void scene_resize(scene_t *sc, int cols, int rows);
void scene_fire(scene_t *sc, ring_kind kind, float ox, float oy);
/* Ring energy at a position, split by kind. */
void scene_rings(const scene_t *sc, float px, float py, float *soft, float *wave);

/* render.c */
int palette_parse_hex(const char *s, v3 *out);
int palette_preset(const char *name, palette_t *out);
int palette_preset_index(const char *name);
int palette_preset_by_index(int idx, palette_t *out);
void render_set_dots(int large); /* 0 = small (default), 1 = large */
int render_get_dots(void);
void render_set_grid(int hex); /* 0 = square, 1 = hex (default) */
int render_get_grid(void);
void render_set_brightness(float b);
float render_get_brightness(void);
uint32_t pack_color(v3 c, color_mode mode);
void render_frame(const scene_t *sc, const palette_t *pal, color_mode mode,
                  cell_t *cells, int cols, int rows);
/* Worst-case bytes emit_* can write for a cols x rows frame. */
size_t emit_capacity(int cols, int rows);
/* Writes only the cells that differ from prev, or all of them if prev is NULL. */
size_t emit_diff(const cell_t *prev, const cell_t *cur, int cols, int rows,
                 color_mode mode, char *out);
/* Writes a full frame as plain rows ending in newlines (for --once). */
size_t emit_plain(const cell_t *cur, int cols, int rows, color_mode mode, char *out);

/* input.c */
typedef enum {
    EV_NONE, EV_QUIT, EV_NEXT, EV_PREV, EV_STYLE, EV_FASTER, EV_SLOWER,
    EV_PAUSE, EV_DOTS, EV_GRID, EV_THEME_NEXT, EV_THEME_PREV, EV_AUTO_ROTATE,
    EV_RESET, EV_BRIGHTER, EV_DIMMER, EV_SOUND, EV_AUDIO, EV_RING, EV_CLICK
} ev_type;

typedef struct {
    ev_type type;
    int arg;  /* EV_STYLE: 0-based style */
    int x, y; /* EV_CLICK: 0-based cell */
} event_t;

/* Decodes one event from the front of buf; returns bytes consumed (>= 1). */
size_t input_next(const char *buf, size_t len, event_t *ev);

/* sound.c */
typedef enum { SND_RING = 0, SND_CLICK = 1, SND_STYLE = 2, SND_COUNT = 3 } sound_kind;
size_t sound_build_wav(sound_kind kind, uint8_t *buf, size_t cap);
void sound_play(sound_kind kind);
void sound_cleanup(void);

/* audio.c: loudness and beats from the speaker output. When the cava program
 * is installed, audio_poll also fills a spectrum and returns 1; otherwise 0. */
int audio_start(void);
void audio_stop(void);
int audio_poll(float dt, float *out_level, int *out_beat, float *bands);
float audio_rms_s16(const int16_t *samples, size_t count);

/* cava.c: spectrum from the optional cava program (raw ASCII output, BANDS bars). */
size_t cava_parse(const char *buf, size_t len, float *bands);
float cava_energy(const float *bands);
#ifndef _WIN32
int cava_start(const char *bin);
void cava_stop(void);
int cava_poll(float *bands);
#endif

/* term.c (POSIX) or term_win.c (Windows) */
int term_stdout_is_tty(void);
void term_stdout_init(void); /* binary stdout; enables escape codes on Windows */
int term_enter(int mouse);
void term_leave(void);
int term_size(int *cols, int *rows);
int term_write(const char *buf, size_t len);
double term_now(void);
int term_wait_input(double timeout_sec, char *buf, size_t cap, long *got);
int term_interrupted(void);
color_mode term_detect_colors(void);

#endif
