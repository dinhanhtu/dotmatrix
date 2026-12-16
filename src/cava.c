/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* _POSIX_C_SOURCE alone hides mkstemp in Apple's headers */
#include "dotmatrix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One frame per line, bars separated by ';' (cava may add a trailing one),
 * 0..1000 each. Only the newest complete line matters. */
size_t cava_parse(const char *buf, size_t len, float *bands) {
    size_t end = len;
    while (end > 0 && buf[end - 1] != '\n')
        end--;
    if (end == 0)
        return 0;
    size_t start = end - 1;
    while (start > 0 && buf[start - 1] != '\n')
        start--;

    size_t n = 0;
    int digits = 0;
    long v = 0;
    for (size_t i = start; i < end; i++) {
        char c = buf[i];
        if (c >= '0' && c <= '9') {
            if (v < 100000)
                v = v * 10 + (c - '0');
            digits = 1;
        } else if (c == ';' || c == '\n') {
            if (digits && n < BANDS) {
                float f = (float)v / 1000.0f;
                bands[n++] = f > 1.0f ? 1.0f : f;
            }
            v = 0;
            digits = 0;
        }
    }
    for (size_t i = n; i < BANDS; i++)
        bands[i] = 0.0f;
    return n;
}

/* Loudness proxy for the beat detector: bass counts as much as everything else. */
float cava_energy(const float *bands) {
    float all = 0.0f, bass = 0.0f;
    for (int i = 0; i < BANDS; i++) {
        all += bands[i];
        if (i < 4)
            bass += bands[i];
    }
    return 0.5f * (all / BANDS) + 0.5f * (bass / 4.0f);
}

#ifndef _WIN32

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int fd = -1;
static pid_t pid = -1;
static char cfg[PATH_MAX];
static char buf[2048];
static size_t used;

static void drop_cfg(void) {
    if (cfg[0]) {
        unlink(cfg);
        cfg[0] = 0;
    }
}

int cava_start(const char *bin) {
    if (fd >= 0)
        return 0;
    const char *tmp = getenv("TMPDIR");
    int n = snprintf(cfg, sizeof cfg, "%s/dotmatrix-cava-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (n < 0 || (size_t)n >= sizeof cfg) {
        cfg[0] = 0;
        return -1;
    }
    int cf = mkstemp(cfg);
    if (cf < 0) {
        cfg[0] = 0;
        return -1;
    }
    /* -p replaces the user's own cava config, so say everything we need. */
    int ok = dprintf(cf,
                     "[general]\nbars = %d\nframerate = 30\n"
                     "[output]\nmethod = raw\nraw_target = /dev/stdout\n"
                     "data_format = ascii\nascii_max_range = 1000\n"
                     "bar_delimiter = 59\nframe_delimiter = 10\n", BANDS) > 0;
    close(cf);
    int pfd[2];
    if (!ok || pipe(pfd) != 0) {
        drop_cfg();
        return -1;
    }
    pid_t p = fork();
    if (p < 0) {
        close(pfd[0]);
        close(pfd[1]);
        drop_cfg();
        return -1;
    }
    if (p == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        if (pfd[1] != STDOUT_FILENO)
            close(pfd[1]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO)
                close(devnull);
        }
        execl(bin, bin, "-p", cfg, (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    int fl = fcntl(pfd[0], F_GETFL, 0);
    if (fl >= 0)
        fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);
    fd = pfd[0];
    pid = p;
    used = 0;
    return 0;
}

void cava_stop(void) {
    if (fd >= 0) {
        close(fd);
        fd = -1;
    }
    if (pid > 0) {
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
        pid = -1;
    }
    drop_cfg();
    used = 0;
}

/* 1 = new frame in bands, 0 = nothing new, -1 = cava is gone. */
int cava_poll(float *bands) {
    if (fd < 0)
        return -1;
    int gone = 0;
    for (;;) {
        if (used == sizeof buf) { /* keep the newest half; the parser only wants the last line */
            memmove(buf, buf + sizeof buf / 2, sizeof buf / 2);
            used = sizeof buf / 2;
        }
        ssize_t r = read(fd, buf + used, sizeof buf - used);
        if (r > 0) {
            used += (size_t)r;
            continue;
        }
        if (r == 0)
            gone = 1;
        break; /* EAGAIN, EOF or an error: nothing more to read now */
    }
    int fresh = cava_parse(buf, used, bands) > 0;
    if (fresh) {
        drop_cfg(); /* cava has read it by now */
        size_t keep = used;
        while (keep > 0 && buf[keep - 1] != '\n')
            keep--;
        memmove(buf, buf + keep, used - keep);
        used -= keep;
    }
    return fresh ? 1 : (gone ? -1 : 0);
}

#endif
