/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE /* _POSIX_C_SOURCE alone hides mkdtemp in Apple's headers */
#endif
#include "dotmatrix.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE 22050
#define WAV_HEADER_SIZE 44
#define MAX_SAMPLES 3200
#define WAV_BUF_CAP (WAV_HEADER_SIZE + MAX_SAMPLES * 2)
#define TWO_PI 6.28318530717958647692f

static void put_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}

static void put_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

size_t sound_build_wav(sound_kind kind, uint8_t *buf, size_t cap) {
    int nsamples;
    switch (kind) {
    case SND_RING:  nsamples = 2100; break; /* ~95 ms */
    case SND_CLICK: nsamples = 2425; break; /* ~110 ms */
    case SND_STYLE: nsamples = 3087; break; /* ~140 ms */
    default: return 0;
    }
    size_t data_bytes = (size_t)nsamples * 2;
    size_t total = WAV_HEADER_SIZE + data_bytes;
    if (!buf || cap < total)
        return 0;

    memcpy(buf + 0, "RIFF", 4);
    put_u32_le(buf + 4, (uint32_t)(total - 8));
    memcpy(buf + 8, "WAVE", 4);
    memcpy(buf + 12, "fmt ", 4);
    put_u32_le(buf + 16, 16);             /* PCM chunk size */
    put_u16_le(buf + 20, 1);              /* PCM format */
    put_u16_le(buf + 22, 1);              /* mono */
    put_u32_le(buf + 24, SAMPLE_RATE);
    put_u32_le(buf + 28, SAMPLE_RATE * 2);
    put_u16_le(buf + 32, 2);              /* block align */
    put_u16_le(buf + 34, 16);             /* bits per sample */
    memcpy(buf + 36, "data", 4);
    put_u32_le(buf + 40, (uint32_t)data_bytes);

    float phase = 0.0f;
    float phase2 = 0.0f;
    for (int i = 0; i < nsamples; i++) {
        float t = (float)i / (float)SAMPLE_RATE;
        float atk = t < 0.003f ? t / 0.003f : 1.0f;
        float s = 0.0f;
        if (kind == SND_RING) {
            float env = atk * expf(-t * 32.0f);
            s = (0.8f * sinf(TWO_PI * 523.25f * t) + 0.2f * sinf(TWO_PI * 1046.5f * t)) * env;
        } else if (kind == SND_CLICK) {
            float freq = 783.99f + 220.0f * (t / 0.11f);
            phase += TWO_PI * freq / (float)SAMPLE_RATE;
            float env = atk * expf(-t * 28.0f);
            s = sinf(phase) * env;
        } else {
            float split = t < 0.06f ? 0.0f : 1.0f;
            phase += TWO_PI * 440.0f / (float)SAMPLE_RATE;
            phase2 += TWO_PI * 659.25f / (float)SAMPLE_RATE;
            float env = atk * expf(-t * 18.0f);
            s = ((1.0f - split) * sinf(phase) + split * sinf(phase2)) * env;
        }
        int v = (int)(s * 9000.0f);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        put_u16_le(buf + WAV_HEADER_SIZE + (size_t)i * 2, (uint16_t)(int16_t)v);
    }
    return total;
}

#ifdef _WIN32

#include <windows.h>
#include <mmsystem.h>

static uint8_t wav_mem[SND_COUNT][WAV_BUF_CAP];
static int wav_ready;

void sound_play(sound_kind kind) {
    if (kind < 0 || kind >= SND_COUNT)
        return;
    if (!wav_ready) {
        for (int i = 0; i < SND_COUNT; i++)
            sound_build_wav((sound_kind)i, wav_mem[i], sizeof wav_mem[i]);
        wav_ready = 1;
    }
    PlaySoundA((LPCSTR)wav_mem[kind], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void sound_cleanup(void) {
    if (wav_ready)
        PlaySoundA(NULL, NULL, 0);
}

#else

#include <fcntl.h>
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int posix_state; /* 0 = uninit, 1 = ready, -1 = unavailable */
static char player_path[PATH_MAX];
static int player_is_aplay;
static char tmp_dir[PATH_MAX];
static char wav_paths[SND_COUNT][PATH_MAX];

static int find_in_path(const char *name, char *out, size_t cap) {
    const char *path = getenv("PATH");
    if (!path)
        return 0;
    const char *p = path;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t len = colon ? (size_t)(colon - p) : strlen(p);
        if (len > 0 && len + 1 + strlen(name) + 1 <= cap) {
            memcpy(out, p, len);
            out[len] = '/';
            strcpy(out + len + 1, name);
            if (access(out, X_OK) == 0)
                return 1;
        }
        if (!colon)
            break;
        p = colon + 1;
    }
    return 0;
}

static void posix_init(void) {
#ifdef __APPLE__
    static const char *const candidates[] = {"afplay"};
#else
    static const char *const candidates[] = {"pw-play", "paplay", "aplay"};
#endif
    int found = 0;
    for (size_t i = 0; i < sizeof candidates / sizeof *candidates; i++) {
        if (find_in_path(candidates[i], player_path, sizeof player_path)) {
            player_is_aplay = strcmp(candidates[i], "aplay") == 0;
            found = 1;
            break;
        }
    }
    if (!found) {
        posix_state = -1;
        return;
    }

    const char *base = getenv("TMPDIR");
    if (!base || !*base)
        base = "/tmp";
    int n = snprintf(tmp_dir, sizeof tmp_dir, "%s/dotmatrix-XXXXXX", base);
    if (n < 0 || (size_t)n >= sizeof tmp_dir || !mkdtemp(tmp_dir)) {
        tmp_dir[0] = 0;
        posix_state = -1;
        return;
    }

    uint8_t buf[WAV_BUF_CAP];
    for (int i = 0; i < SND_COUNT; i++) {
        size_t len = sound_build_wav((sound_kind)i, buf, sizeof buf);
        int pn = snprintf(wav_paths[i], sizeof wav_paths[i], "%s/%d.wav", tmp_dir, i);
        if (len == 0 || pn < 0 || (size_t)pn >= sizeof wav_paths[i]) {
            sound_cleanup();
            posix_state = -1;
            return;
        }
        FILE *f = fopen(wav_paths[i], "wb");
        if (!f || fwrite(buf, 1, len, f) != len) {
            if (f) fclose(f);
            sound_cleanup();
            posix_state = -1;
            return;
        }
        fclose(f);
    }
    posix_state = 1;
}

void sound_play(sound_kind kind) {
    if (kind < 0 || kind >= SND_COUNT)
        return;
    if (posix_state == 0)
        posix_init();
    if (posix_state != 1)
        return;

    while (waitpid(-1, NULL, WNOHANG) > 0) {}

    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        if (player_is_aplay) {
            char *argv[] = {player_path, "-q", wav_paths[kind], NULL};
            execv(player_path, argv);
        } else {
            char *argv[] = {player_path, wav_paths[kind], NULL};
            execv(player_path, argv);
        }
        _exit(127);
    }
}

void sound_cleanup(void) {
    if (tmp_dir[0]) {
        for (int i = 0; i < SND_COUNT; i++) {
            if (wav_paths[i][0]) {
                unlink(wav_paths[i]);
                wav_paths[i][0] = 0;
            }
        }
        rmdir(tmp_dir);
        tmp_dir[0] = 0;
    }
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
    posix_state = 0;
}

#endif
