/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#define _POSIX_C_SOURCE 200809L
#include "dotmatrix.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static struct termios saved;
static int have_saved;
static int entered;
static int mouse_on;
static volatile sig_atomic_t interrupted;

static void on_signal(int sig) {
    (void)sig;
    interrupted = 1;
}

int term_write(const char *buf, size_t len) {
    while (len > 0) {
        ssize_t w = write(STDOUT_FILENO, buf, len);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf += w;
        len -= (size_t)w;
    }
    return 0;
}

#define WRITE_LIT(s) term_write((s), sizeof(s) - 1)

void term_stdout_init(void) {}

int term_stdout_is_tty(void) { return isatty(STDOUT_FILENO); }

void term_leave(void) {
    if (!entered)
        return;
    entered = 0;
    if (mouse_on)
        WRITE_LIT("\x1b[?1000l\x1b[?1006l");
    WRITE_LIT("\x1b[0m\x1b[?25h\x1b[?1049l");
    if (have_saved)
        tcsetattr(STDIN_FILENO, TCSANOW, &saved);
}

int term_enter(int mouse) {
    if (tcgetattr(STDIN_FILENO, &saved) == 0) {
        have_saved = 1;
        struct termios raw = saved;
        raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    atexit(term_leave);
    entered = 1;
    if (WRITE_LIT("\x1b[?1049h\x1b[?25l\x1b[2J") != 0)
        return -1;
    if (mouse) {
        mouse_on = 1;
        WRITE_LIT("\x1b[?1000h\x1b[?1006h");
    }
    return 0;
}

int term_size(int *cols, int *rows) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 && ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) != 0)
        return -1;
    if (ws.ws_col == 0 || ws.ws_row == 0)
        return -1;
    *cols = ws.ws_col;
    *rows = ws.ws_row;
    return 0;
}

double term_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* Waits up to timeout_sec for input. Returns 1 if bytes were read into buf
 * (count in *got), 0 on timeout or signal, -1 if stdin is closed. */
int term_wait_input(double timeout_sec, char *buf, size_t cap, long *got) {
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(STDIN_FILENO, &rfds);
    if (timeout_sec < 0)
        timeout_sec = 0;
    struct timeval tv = {(time_t)timeout_sec, (suseconds_t)((timeout_sec - (double)(time_t)timeout_sec) * 1e6)};
    int r = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
    if (r <= 0)
        return 0;
    ssize_t n = read(STDIN_FILENO, buf, cap);
    if (n < 0)
        return errno == EINTR || errno == EAGAIN ? 0 : -1;
    if (n == 0)
        return -1;
    *got = (long)n;
    return 1;
}

int term_interrupted(void) { return interrupted; }

color_mode term_detect_colors(void) {
    const char *ct = getenv("COLORTERM");
    if (ct && (strstr(ct, "truecolor") || strstr(ct, "24bit")))
        return COLORS_TRUE;
    const char *t = getenv("TERM");
    if (t && (strstr(t, "direct") || strstr(t, "kitty")))
        return COLORS_TRUE;
    return COLORS_256;
}
