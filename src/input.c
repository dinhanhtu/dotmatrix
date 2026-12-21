/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
#include "dotmatrix.h"

#include <stdio.h>

static size_t csi_length(const char *buf, size_t len) {
    /* ESC [ params... final(0x40-0x7e); unterminated input is consumed whole. */
    for (size_t i = 2; i < len; i++)
        if ((unsigned char)buf[i] >= 0x40 && (unsigned char)buf[i] <= 0x7e)
            return i + 1;
    return len;
}

size_t input_next(const char *buf, size_t len, event_t *ev) {
    ev->type = EV_NONE;
    ev->arg = ev->x = ev->y = 0;

    unsigned char c = (unsigned char)buf[0];
    if (c == 0x1b) {
        if (len == 1) {
            ev->type = EV_QUIT; /* a lone Esc */
            return 1;
        }
        if (len >= 3 && buf[1] == '[' && buf[2] == '<') { /* SGR mouse: ESC [ < b ; x ; y M|m */
            size_t n = csi_length(buf, len);
            char tmp[32];
            size_t body = n > 3 ? n - 3 : 0;
            if (body >= sizeof tmp)
                return n;
            for (size_t i = 0; i < body; i++)
                tmp[i] = buf[3 + i];
            tmp[body] = 0;
            int b, x, y;
            char fin;
            if (sscanf(tmp, "%d;%d;%d%c", &b, &x, &y, &fin) == 4 && fin == 'M' && b == 0) {
                ev->type = EV_CLICK;
                ev->x = x - 1;
                ev->y = y - 1;
            }
            return n;
        }
        return buf[1] == '[' ? csi_length(buf, len) : 1; /* arrows etc. are ignored */
    }

    switch (c) {
    case 'q': case 'Q': ev->type = EV_QUIT; break;
    case ' ': case 'n': ev->type = EV_NEXT; break;
    case 'N': case 'b': ev->type = EV_PREV; break;
    case '+': case '=': ev->type = EV_FASTER; break;
    case '-': case '_': ev->type = EV_SLOWER; break;
    case 'p': case 'P': ev->type = EV_PAUSE; break;
    case 'd': case 'D': ev->type = EV_DOTS; break;
    case 'g': case 'G': ev->type = EV_GRID; break;
    case 't': ev->type = EV_THEME_NEXT; break;
    case 'T': ev->type = EV_THEME_PREV; break;
    case 'r': case 'R': ev->type = EV_AUTO_ROTATE; break;
    case '0': ev->type = EV_RESET; break;
    case ']': ev->type = EV_BRIGHTER; break;
    case '[': ev->type = EV_DIMMER; break;
    case 'm': case 'M': ev->type = EV_SOUND; break;
    case 'a': case 'A': ev->type = EV_AUDIO; break;
    default:
        if (c >= '1' && c <= '9' && c - '1' < STYLE_COUNT) {
            ev->type = EV_STYLE;
            ev->arg = c - '1';
        } else if (c >= 0x20 || c == '\r' || c == '\n') {
            ev->type = EV_RING;
        }
    }
    return 1;
}
