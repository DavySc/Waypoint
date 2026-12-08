#include "unicode.h"

/* PropList.txt of Unicode 15.1.0, every line with property White_Space.
   The set has not changed since Unicode 6.3; harness/ctests/unicode_test.c
   compares it with the reference model's set for every code point. */
bool wp_unicode_is_white_space(uint32_t cp)
{
    return (cp >= 0x0009 && cp <= 0x000D) || cp == 0x0020 || cp == 0x0085 || cp == 0x00A0 ||
           cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||
           cp == 0x202F || cp == 0x205F || cp == 0x3000;
}
