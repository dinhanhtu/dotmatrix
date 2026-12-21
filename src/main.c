/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#define _POSIX_C_SOURCE 200809L
#include "dotmatrix.h"

#include <getopt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int style;          /* -1 = random, rotating */
    double interval;    /* seconds between style changes; 0 = never */
    double fps;
    double speed;
    int screensaver;    /* any key quits */
    int once;           /* print one frame and exit */
    double at;          /* --once: scene time */
    int cols, rows;     /* --once: size; 0 = terminal */
    int have_colors;
    color_mode colors;
    int sound;
    int audio;
    int theme_idx;
    palette_t pal;
    unsigned seed;
    int have_seed;
} options_t;

static void usage(FILE *f) {
    fprintf(f,
        "usage: dotmatrix [options]\n"
        "\n"
        "Animated dot-matrix backdrops for the terminal.\n"
        "\n"
        "  -s, --screensaver     exit on any key (like cmatrix -s)\n"
        "  -S, --style STYLE     a name from --list, or 1-13 (default: random)\n"
        "  -i, --interval SEC    seconds between random style changes, 0 = never (default 30)\n"
        "  -t, --theme NAME      blue|red|green|violet|amber|mono (default blue)\n"
        "  -a, --accent RRGGBB   accent colour (overrides the theme)\n"
        "  -d, --dim RRGGBB      resting dot colour (overrides the theme)\n"
        "  -f, --fps N           frames per second (default 15)\n"
        "  -v, --speed X         animation speed multiplier (default 1)\n"
        "  -c, --colors MODE     auto|true|256|none (default auto)\n"
        "      --dots SIZE       small|large dot glyphs (default small)\n"
        "      --grid TYPE       square|hex dot grid (default hex)\n"
        "      --sound           enable sound effects on keys and clicks\n"
        "      --audio           react to speaker audio output (music, meetings)\n"
        "      --seed N          seed the random style choice\n"
        "      --once            print one frame to stdout and exit\n"
        "      --at SEC          with --once: animation time (default 0)\n"
        "      --size COLSxROWS  with --once: frame size (default: terminal)\n"
        "  -l, --list            list styles and themes\n"
        "  -V, --version\n"
        "  -h, --help\n"
        "\n"
        "Keys (without -s): q/Esc quit, space/n next, N/b previous, 1-9 pick a style,\n"
        "r auto-rotate, t/T theme, d dot size, g grid type, +/- speed, [/] brightness, p pause,\n"
        "m sound, a audio-reactive, 0 reset. Any other key or a mouse click sends a ring.\n");
}

static void list_all(void) {
    puts("styles:");
    for (int i = 0; i < STYLE_COUNT; i++)
        printf("  %d  %s\n", i + 1, style_names[i]);
    puts("themes:\n  blue red green violet amber mono");
}

static int parse_options(int argc, char **argv, options_t *o) {
    static const struct option longopts[] = {
        {"screensaver", no_argument, 0, 's'}, {"style", required_argument, 0, 'S'},
        {"interval", required_argument, 0, 'i'}, {"theme", required_argument, 0, 't'},
        {"accent", required_argument, 0, 'a'}, {"dim", required_argument, 0, 'd'},
        {"fps", required_argument, 0, 'f'}, {"speed", required_argument, 0, 'v'},
        {"colors", required_argument, 0, 'c'}, {"seed", required_argument, 0, 1000},
        {"once", no_argument, 0, 1001}, {"at", required_argument, 0, 1002},
        {"size", required_argument, 0, 1003}, {"dots", required_argument, 0, 1004},
        {"grid", required_argument, 0, 1007},
        {"sound", no_argument, 0, 1005}, {"audio", no_argument, 0, 1006},
        {"list", no_argument, 0, 'l'},
        {"version", no_argument, 0, 'V'}, {"help", no_argument, 0, 'h'}, {0, 0, 0, 0},
    };
    int c;
    while ((c = getopt_long(argc, argv, "sS:i:t:a:d:f:v:c:lVh", longopts, NULL)) != -1) {
        switch (c) {
        case 's': o->screensaver = 1; break;
        case 'S':
            o->style = style_by_name(optarg);
            if (o->style < 0 && strcmp(optarg, "random") != 0) {
                fprintf(stderr, "dotmatrix: unknown style '%s' (see --list)\n", optarg);
                return -1;
            }
            break;
        case 'i': o->interval = atof(optarg); break;
        case 't': {
            int idx = palette_preset_index(optarg);
            if (idx < 0) {
                fprintf(stderr, "dotmatrix: unknown theme '%s' (see --list)\n", optarg);
                return -1;
            }
            o->theme_idx = idx;
            palette_preset_by_index(idx, &o->pal);
            break;
        }
        case 'a':
            if (!palette_parse_hex(optarg, &o->pal.accent)) {
                fprintf(stderr, "dotmatrix: --accent wants RRGGBB, got '%s'\n", optarg);
                return -1;
            }
            break;
        case 'd':
            if (!palette_parse_hex(optarg, &o->pal.dim)) {
                fprintf(stderr, "dotmatrix: --dim wants RRGGBB, got '%s'\n", optarg);
                return -1;
            }
            break;
        case 'f':
            o->fps = atof(optarg);
            if (o->fps < 1 || o->fps > 120) {
                fprintf(stderr, "dotmatrix: --fps must be 1-120\n");
                return -1;
            }
            break;
        case 'v':
            o->speed = atof(optarg);
            if (o->speed <= 0) {
                fprintf(stderr, "dotmatrix: --speed must be positive\n");
                return -1;
            }
            break;
        case 'c':
            o->have_colors = 1;
            if (!strcmp(optarg, "auto")) o->have_colors = 0;
            else if (!strcmp(optarg, "true")) o->colors = COLORS_TRUE;
            else if (!strcmp(optarg, "256")) o->colors = COLORS_256;
            else if (!strcmp(optarg, "none")) o->colors = COLORS_NONE;
            else {
                fprintf(stderr, "dotmatrix: --colors is auto, true, 256 or none\n");
                return -1;
            }
            break;
        case 1000: o->seed = (unsigned)strtoul(optarg, NULL, 10); o->have_seed = 1; break;
        case 1001: o->once = 1; break;
        case 1002: o->at = atof(optarg); break;
        case 1003:
            if (sscanf(optarg, "%dx%d", &o->cols, &o->rows) != 2 || o->cols < 1 || o->rows < 1) {
                fprintf(stderr, "dotmatrix: --size wants COLSxROWS\n");
                return -1;
            }
            break;
        case 1004:
            if (!strcmp(optarg, "small")) render_set_dots(0);
            else if (!strcmp(optarg, "large")) render_set_dots(1);
            else {
                fprintf(stderr, "dotmatrix: --dots is small or large\n");
                return -1;
            }
            break;
        case 1005: o->sound = 1; break;
        case 1006: o->audio = 1; break;
        case 1007:
            if (!strcmp(optarg, "square")) render_set_grid(0);
            else if (!strcmp(optarg, "hex")) render_set_grid(1);
            else {
                fprintf(stderr, "dotmatrix: --grid is square or hex\n");
                return -1;
            }
            break;
        case 'l': list_all(); exit(0);
        case 'V': printf("dotmatrix %s\n", DM_VERSION); exit(0);
        case 'h': usage(stdout); exit(0);
        default: usage(stderr); return -1;
        }
    }
    if (optind < argc) {
        fprintf(stderr, "dotmatrix: unexpected argument '%s'\n", argv[optind]);
        return -1;
    }
    return 0;
}

static int pick_other(int current) {
    return (current + 1 + rand() % (STYLE_COUNT - 1)) % STYLE_COUNT;
}

static int run_once(const options_t *o, color_mode mode) {
    term_stdout_init();
    int cols = o->cols, rows = o->rows;
    if (cols == 0 && term_size(&cols, &rows) != 0) {
        cols = 80;
        rows = 24;
    }
    scene_t sc;
    scene_init(&sc, o->style >= 0 ? o->style : rand() % STYLE_COUNT);
    scene_resize(&sc, cols, rows);
    sc.time = (float)o->at;

    cell_t *cells = malloc((size_t)cols * rows * sizeof *cells);
    char *out = malloc(emit_capacity(cols, rows));
    if (!cells || !out) {
        free(cells);
        free(out);
        return 1;
    }
    render_frame(&sc, &o->pal, mode, cells, cols, rows);
    size_t n = emit_plain(cells, cols, rows, mode, out);
    fwrite(out, 1, n, stdout);
    free(cells);
    free(out);
    return 0;
}

static int run_live(const options_t *o, color_mode mode) {
    if (!term_stdout_is_tty()) {
        fprintf(stderr, "dotmatrix: stdout is not a terminal (use --once to print a frame)\n");
        return 1;
    }
    if (term_enter(!o->screensaver) != 0)
        return 1;

    scene_t sc;
    scene_init(&sc, o->style >= 0 ? o->style : rand() % STYLE_COUNT);

    int cols = 0, rows = 0;
    cell_t *prev = NULL, *cur = NULL;
    char *out = NULL;
    int rc = 0;

    const double frame = 1.0 / o->fps;
    double speed = o->speed, paused_at = -1;
    palette_t pal = o->pal;
    int theme_idx = o->theme_idx;
    int sound_on = o->sound;
    int audio_on = o->audio && audio_start() == 0;
    int auto_rotate = o->style < 0;
    double rot_interval = o->interval > 0 ? o->interval : 30.0;
    double last = term_now(), start = last;
    double fade_start = -1000.0, next_switch = (auto_rotate && o->interval > 0) ? o->interval : -1;
    /* Terminals may answer the mode switches above; those bytes are not a keypress. */
    const double quiet_until = start + 0.4;
    int quit = 0;

    while (!quit && !term_interrupted()) {
        double t0 = term_now();
        double dt = t0 - last;
        if (paused_at < 0)
            sc.time += (float)(dt * speed);
        last = t0;
        double wall = t0 - start;

        if (audio_on) {
            int beat = 0;
            sc.has_bands = audio_poll((float)dt, &sc.audio_level, &beat, sc.bands);
            if (beat && sc.resx > 0 && sc.resy > 0) {
                float ox = sc.resx * (0.25f + 0.5f * ((float)rand() / (float)RAND_MAX));
                float oy = sc.resy * (0.25f + 0.5f * ((float)rand() / (float)RAND_MAX));
                scene_fire(&sc, RING_SOFT, ox, oy);
            }
        } else {
            sc.audio_level = 0.0f;
            sc.has_bands = 0;
        }

        int c, r;
        if (term_size(&c, &r) != 0)
            break;
        if (c != cols || r != rows) {
            cols = c;
            rows = r;
            free(prev); free(cur); free(out);
            prev = calloc((size_t)cols * rows, sizeof *prev);
            cur = calloc((size_t)cols * rows, sizeof *cur);
            out = malloc(emit_capacity(cols, rows));
            if (!prev || !cur || !out) {
                rc = 1;
                break;
            }
            scene_resize(&sc, cols, rows);
            term_write("\x1b[2J", 4);
            memset(prev, 0xff, (size_t)cols * rows * sizeof *prev); /* differs from anything rendered */
        }

        if (auto_rotate && next_switch > 0 && wall >= next_switch) {
            sc.style_a = sc.style_b;
            sc.style_b = pick_other(sc.style_b);
            fade_start = wall;
            next_switch = wall + rot_interval;
        }
        {
            double b = (wall - fade_start) / FADE_SEC;
            sc.blend = (float)(b < 0 ? 0 : b > 1 ? 1 : b);
        }

        render_frame(&sc, &pal, mode, cur, cols, rows);
        size_t n = emit_diff(prev, cur, cols, rows, mode, out);
        if (n > 0 && term_write(out, n) != 0)
            break;
        cell_t *tmp = prev; prev = cur; cur = tmp;

        char buf[128];
        long got = 0;
        int w = term_wait_input(frame - (term_now() - t0), buf, sizeof buf, &got);
        if (w < 0) break;
        if (w == 0 || term_now() < quiet_until)
            continue;
        if (o->screensaver) {
            quit = 1;
            continue;
        }
        for (long i = 0; i < got && !quit;) {
            event_t ev;
            i += (long)input_next(buf + i, (size_t)(got - i), &ev);
            switch (ev.type) {
            case EV_QUIT: quit = 1; break;
            case EV_NEXT: case EV_PREV: case EV_STYLE: {
                int to = ev.type == EV_STYLE ? ev.arg
                    : ev.type == EV_NEXT ? (sc.style_b + 1) % STYLE_COUNT
                    : (sc.style_b + STYLE_COUNT - 1) % STYLE_COUNT;
                if (to != sc.style_b) {
                    sc.style_a = sc.style_b;
                    sc.style_b = to;
                    fade_start = wall;
                    if (auto_rotate)
                        next_switch = wall + rot_interval;
                    if (sound_on)
                        sound_play(SND_STYLE);
                }
                break;
            }
            case EV_FASTER: speed = speed * 1.25 > 8 ? 8 : speed * 1.25; break;
            case EV_SLOWER: speed = speed / 1.25 < 0.1 ? 0.1 : speed / 1.25; break;
            case EV_PAUSE: paused_at = paused_at < 0 ? sc.time : -1; break;
            case EV_DOTS:
                render_set_dots(!render_get_dots());
                memset(prev, 0xff, (size_t)cols * rows * sizeof *prev);
                break;
            case EV_GRID:
                render_set_grid(!render_get_grid());
                memset(prev, 0xff, (size_t)cols * rows * sizeof *prev);
                break;
            case EV_THEME_NEXT:
                theme_idx = (theme_idx + 1) % THEME_COUNT;
                palette_preset_by_index(theme_idx, &pal);
                break;
            case EV_THEME_PREV:
                theme_idx = theme_idx <= 0 ? THEME_COUNT - 1 : theme_idx - 1;
                palette_preset_by_index(theme_idx, &pal);
                break;
            case EV_AUTO_ROTATE:
                auto_rotate = !auto_rotate;
                next_switch = auto_rotate ? wall + rot_interval : -1;
                break;
            case EV_RESET:
                speed = 1.0;
                paused_at = -1;
                render_set_brightness(1.0f);
                break;
            case EV_BRIGHTER: render_set_brightness(render_get_brightness() * 1.15f); break;
            case EV_DIMMER: render_set_brightness(render_get_brightness() / 1.15f); break;
            case EV_SOUND:
                sound_on = !sound_on;
                if (sound_on)
                    sound_play(SND_RING);
                break;
            case EV_AUDIO:
                if (audio_on) {
                    audio_stop();
                    audio_on = 0;
                } else if (audio_start() == 0) {
                    audio_on = 1;
                }
                break;
            case EV_RING:
                scene_fire(&sc, RING_SOFT, sc.resx * 0.5f, sc.resy * 0.5f);
                if (sound_on)
                    sound_play(SND_RING);
                break;
            case EV_CLICK:
                scene_fire(&sc, RING_WAVE, (ev.x + 0.5f) * CELL_W, (ev.y + 0.5f) * CELL_H);
                if (sound_on)
                    sound_play(SND_CLICK);
                break;
            case EV_NONE: break;
            }
        }
    }

    audio_stop();
    sound_cleanup();
    free(prev); free(cur); free(out);
    return rc;
}

int main(int argc, char **argv) {
    options_t o = {.style = -1, .interval = 30, .fps = 15, .speed = 1};
    palette_preset("blue", &o.pal);
    if (parse_options(argc, argv, &o) != 0)
        return 2;

    srand(o.have_seed ? o.seed : (unsigned)(term_now() * 1000.0) ^ (unsigned)getpid());
    color_mode mode = o.have_colors ? o.colors : term_detect_colors();
    if (o.once && !o.have_colors && !term_stdout_is_tty())
        mode = COLORS_NONE; /* piped output defaults to plain text */

    return o.once ? run_once(&o, mode) : run_live(&o, mode);
}
