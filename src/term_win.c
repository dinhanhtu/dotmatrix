/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* Windows console backend. Needs Windows 10 1809 or later for virtual
 * terminal sequences; the escape-sequence output is the same as on POSIX. */
#include "dotmatrix.h"

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

static HANDLE hin, hout;
static DWORD saved_in, saved_out;
static UINT saved_cp;
static int have_in, have_out, entered, mouse_on;
static volatile LONG interrupted;
static LARGE_INTEGER freq;

static BOOL WINAPI on_ctrl(DWORD type) {
    (void)type;
    InterlockedExchange(&interrupted, 1);
    return TRUE;
}

int term_write(const char *buf, size_t len) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    while (len > 0) {
        DWORD w = 0;
        if (!WriteFile(h, buf, len > 65536 ? 65536 : (DWORD)len, &w, NULL) || w == 0)
            return -1;
        buf += w;
        len -= w;
    }
    return 0;
}

#define WRITE_LIT(s) term_write((s), sizeof(s) - 1)

/* The C runtime's isatty() is also true for NUL, so ask the console. */
int term_stdout_is_tty(void) {
    DWORD m;
    return GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &m) != 0;
}

void term_stdout_init(void) {
    _setmode(_fileno(stdout), _O_BINARY);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD m;
    if (GetConsoleMode(h, &m))
        SetConsoleMode(h, m | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

void term_leave(void) {
    if (!entered)
        return;
    entered = 0;
    if (mouse_on)
        WRITE_LIT("\x1b[?1000l\x1b[?1006l");
    WRITE_LIT("\x1b[0m\x1b[?25h\x1b[?1049l");
    if (have_in)
        SetConsoleMode(hin, saved_in);
    if (have_out)
        SetConsoleMode(hout, saved_out);
    if (saved_cp)
        SetConsoleOutputCP(saved_cp);
}

int term_enter(int mouse) {
    hin = GetStdHandle(STD_INPUT_HANDLE);
    hout = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleMode(hout, &saved_out)) {
        have_out = 1;
        if (!SetConsoleMode(hout, saved_out | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
            have_out = 0;
            return -1;
        }
    }
    if (GetConsoleMode(hin, &saved_in)) {
        have_in = 1;
        DWORD raw = saved_in;
        raw &= ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_QUICK_EDIT_MODE);
        raw |= ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_EXTENDED_FLAGS;
        SetConsoleMode(hin, raw);
    }
    saved_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(on_ctrl, TRUE);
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
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info))
        return -1;
    int c = info.srWindow.Right - info.srWindow.Left + 1;
    int r = info.srWindow.Bottom - info.srWindow.Top + 1;
    if (c <= 0 || r <= 0)
        return -1;
    *cols = c;
    *rows = r;
    return 0;
}

double term_now(void) {
    LARGE_INTEGER t;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)freq.QuadPart;
}

/* Waits up to timeout_sec for input. Returns 1 if bytes were read into buf
 * (count in *got), 0 on timeout or interrupt, -1 if stdin is closed. */
int term_wait_input(double timeout_sec, char *buf, size_t cap, long *got) {
    if (timeout_sec < 0)
        timeout_sec = 0;
    if (!have_in) { /* stdin is a pipe or file */
        HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
        DWORD avail = 0, n = 0;
        if (GetFileType(h) == FILE_TYPE_PIPE) {
            if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL))
                return -1;
            if (avail == 0) {
                Sleep((DWORD)(timeout_sec * 1000.0));
                return 0;
            }
        }
        if (!ReadFile(h, buf, cap > 0xFFFF ? 0xFFFF : (DWORD)cap, &n, NULL) || n == 0)
            return -1;
        *got = (long)n;
        return 1;
    }

    DWORD ms = (DWORD)(timeout_sec * 1000.0);
    if (WaitForSingleObject(hin, ms) != WAIT_OBJECT_0)
        return 0;

    /* The console queue also holds resize, focus and key-up records; keep
     * only the characters of key-down records. With virtual terminal input
     * enabled, escape sequences arrive as one record per character. */
    INPUT_RECORD recs[64];
    DWORD nrec = 0;
    if (!ReadConsoleInputW(hin, recs, 64, &nrec))
        return -1;
    WCHAR wide[64];
    int nw = 0;
    for (DWORD i = 0; i < nrec; i++) {
        if (recs[i].EventType != KEY_EVENT || !recs[i].Event.KeyEvent.bKeyDown)
            continue;
        WCHAR ch = recs[i].Event.KeyEvent.uChar.UnicodeChar;
        if (ch == 0)
            continue;
        for (WORD k = 0; k < recs[i].Event.KeyEvent.wRepeatCount && nw < 64; k++)
            wide[nw++] = ch;
    }
    if (nw == 0)
        return 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, nw, buf, (int)(cap > 0x7FFF ? 0x7FFF : cap), NULL, NULL);
    if (n <= 0)
        return 0;
    *got = n;
    return 1;
}

int term_interrupted(void) { return InterlockedCompareExchange(&interrupted, 0, 0) != 0; }

color_mode term_detect_colors(void) {
    /* Windows Terminal and conhost on Windows 10 1809+ render 24-bit colour. */
    return COLORS_TRUE;
}
