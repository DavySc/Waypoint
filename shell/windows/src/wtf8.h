/*
 * UTF-16 from a Windows text field to the WTF-8 the core takes (STYLE.md
 * CONV-11): a surrogate pair becomes the one character it stands for, in
 * four bytes; a lone surrogate keeps its three-byte form, so that the core
 * drops it (SPEC 0.3) the same way on both platforms.  Lossless, unlike
 * WideCharToMultiByte, which turns a lone surrogate into U+FFFD.
 */
#ifndef WPW_WTF8_H
#define WPW_WTF8_H

#include <stddef.h>
#include <stdint.h>

/* Writes the WTF-8 of the `n` code units at `in` to `out` (when not NULL)
   and returns its length in bytes, without a NUL.  At most 3 * n. */
size_t wpw_wtf8_from_utf16(const uint16_t *in, size_t n, char *out);

#endif
