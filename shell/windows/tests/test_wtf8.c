/* WTF-8 from UTF-16 (CONV-11): pairs join, lone surrogates keep their
   three bytes, the length is exact, and nothing is read past `n`. */
#include "check.h"
#include "wtf8.h"

#include <stdlib.h>
#include <string.h>

static void same(const uint16_t *in, size_t n, const char *want, size_t want_len)
{
    size_t len = wpw_wtf8_from_utf16(in, n, NULL);
    CHECK(len == want_len);
    char *out = malloc(len + 1); /* exact size: ASan sees one byte over */
    size_t got = wpw_wtf8_from_utf16(in, n, out);
    CHECK(got == len && memcmp(out, want, want_len) == 0);
    free(out);
}

int main(void)
{
    const uint16_t ascii[] = {'a', 'b'};
    same(ascii, 2, "ab", 2);
    same(ascii, 0, "", 0);
    const uint16_t two[] = {0x00E9, 0x07FF};
    same(two, 2, "\xC3\xA9\xDF\xBF", 4);
    const uint16_t three[] = {0x20AC, 0xFFFF};
    same(three, 2, "\xE2\x82\xAC\xEF\xBF\xBF", 6);
    const uint16_t pair[] = {0xD83D, 0xDE00}; /* U+1F600 */
    same(pair, 2, "\xF0\x9F\x98\x80", 4);
    const uint16_t nul[] = {0x0000};
    same(nul, 1, "\0", 1);
    /* Lone surrogates: high at the end, low alone, high before a non-low,
       two highs, a reversed pair. */
    const uint16_t hi_end[] = {'x', 0xD83D};
    same(hi_end, 2, "x\xED\xA0\xBD", 4);
    const uint16_t lo[] = {0xDE00, 'y'};
    same(lo, 2, "\xED\xB8\x80y", 4);
    const uint16_t hi_x[] = {0xD83D, 'z'};
    same(hi_x, 2, "\xED\xA0\xBDz", 4);
    const uint16_t hi_hi_lo[] = {0xD83D, 0xD83D, 0xDE00};
    same(hi_hi_lo, 3, "\xED\xA0\xBD\xF0\x9F\x98\x80", 7);
    const uint16_t reversed[] = {0xDE00, 0xD83D};
    same(reversed, 2, "\xED\xB8\x80\xED\xA0\xBD", 6);
    /* The pair is cut by `n`: its high half is lone. */
    same(pair, 1, "\xED\xA0\xBD", 3);
    CHECK_DONE();
}
