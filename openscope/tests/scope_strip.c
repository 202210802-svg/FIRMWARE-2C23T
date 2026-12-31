#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/scope_strip.h"

int main(void) {
    assert(!scope_strip_height(0));
    for (unsigned n = 1; n <= SCOPE_STRIP_MAX_CELLS; ++n) {
        scope_strip_t s = scope_strip_layout((uint8_t)n);
        assert(s.cols && s.cols * s.rows >= n && s.cols * (s.rows - 1u) < n);
        // Never more than a third of the plot, and what is left of it always
        // divides into eight equal divisions.
        assert(scope_strip_height((uint8_t)n) <= 56u);
        assert(scope_strip_height((uint8_t)n) % SCOPE_STRIP_UNIT == 0);
        assert(scope_strip_height((uint8_t)n) >= s.rows * s.row_h + SCOPE_STRIP_PAD);
        assert(scope_strip_height((uint8_t)n) >= scope_strip_height((uint8_t)(n - 1u)));
    }
    assert(scope_strip_height(2) == 24 && scope_strip_height(4) == 40);
    assert(scope_strip_layout(4).cols == 2 && scope_strip_layout(4).rows == 2);
    assert(!scope_strip_layout(6).dense && scope_strip_layout(7).dense);
    assert(scope_strip_height(200) == scope_strip_height(SCOPE_STRIP_MAX_CELLS));

    char v[16] = "-12.345 V";
    assert(scope_strip_shorten(v) && !strcmp(v, "-12.34 V"));
    assert(scope_strip_shorten(v) && !strcmp(v, "-12.3 V"));
    assert(scope_strip_shorten(v) && !strcmp(v, "-12 V"));
    assert(!scope_strip_shorten(v) && !strcmp(v, "-12 V"));
    strcpy(v, "CLIP");
    assert(!scope_strip_shorten(v) && !strcmp(v, "CLIP"));
    strcpy(v, "50.0%");
    assert(scope_strip_shorten(v) && !strcmp(v, "50%"));
    puts("Scope strip: rows, columns, heights and shortened values passed");
    return 0;
}
