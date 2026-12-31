// Where the scope's readings go. Pure geometry and text: no drawing, no state.
#include "scope_strip.h"

scope_strip_t scope_strip_layout(uint8_t cells) {
    enum { WIDE_COLS = 3, WIDE_MAX = 6, DENSE_COLS = 4, DENSE_WIDE_MAX = 9 };
    scope_strip_t s = {0, 0, 0, 0};

    if (!cells) {
        return s;
    }
    if (cells > SCOPE_STRIP_MAX_CELLS) {
        cells = SCOPE_STRIP_MAX_CELLS;
    }
    s.dense = cells > WIDE_MAX;
    s.row_h = s.dense ? SCOPE_STRIP_DENSE_ROW_H : SCOPE_STRIP_ROW_H;
    if (cells < WIDE_COLS) {
        s.cols = cells;
    } else if (cells == 4u) {
        s.cols = 2; // two full rows rather than three and one
    } else {
        s.cols = cells > DENSE_WIDE_MAX ? DENSE_COLS : WIDE_COLS;
    }
    s.rows = (uint8_t)((cells + s.cols - 1u) / s.cols);
    return s;
}

uint8_t scope_strip_height(uint8_t cells) {
    scope_strip_t s = scope_strip_layout(cells);
    if (!s.rows) return 0;
    return (uint8_t)((s.rows * s.row_h + SCOPE_STRIP_PAD + SCOPE_STRIP_UNIT - 1u) / SCOPE_STRIP_UNIT * SCOPE_STRIP_UNIT);
}

uint8_t scope_strip_shorten(char *value) {
    char *dot = value;
    char *end;

    while (*dot && *dot != '.') {
        ++dot;
    }
    if (!*dot) {
        return 0;
    }
    end = dot + 1;
    while (*end >= '0' && *end <= '9') {
        ++end;
    }
    // Remove one decimal, and the point together with the last one.
    {
        char *to = end - 1;
        if (to <= dot + 1) {
            to = dot;
        }
        while ((*to++ = *end++)) {
        }
    }
    return 1;
}
