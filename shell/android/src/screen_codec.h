/*
 * A screen as bytes, for the Kotlin side (the Android shell's way across
 * JNI: one byte array per screen instead of a JNI call per field).  The
 * UI thread takes a snapshot from the bridge, encodes it, frees it, and
 * hands the bytes to Kotlin, which decodes them into immutable objects
 * (app/src/main/java/app/waypoint/ScreenCodec.kt).  Nothing is shared.
 *
 * The format, all little-endian:
 *   u8 version (2)
 *   u64 seq, i32 status, str exit_message
 *   when status is WP_OK, the screen, field by field in the order of
 *   wp_screen in waypoint.h (encode_screen below is the definition).
 * A str is an i32 byte length, -1 for NULL, then that many bytes of UTF-8
 * (as the core wrote them; no NUL).  A bool is a u8 0 or 1.  A list is an
 * i32 count and the items.  An id, day or stamp's d is a str.
 *
 * Both sides change together: test_codec.c checks the bytes of a known
 * screen against tests/golden/screen.bin, and the Kotlin unit test decodes
 * that file.
 */
#ifndef WPA_SCREEN_CODEC_H
#define WPA_SCREEN_CODEC_H

#include "snapshot.h"

#define WPA_CODEC_VERSION 10

/* The bytes of `snapshot` in a new allocation, length in `*len`; NULL when
   memory ran out. */
uint8_t *wpa_encode_snapshot(const wpw_snapshot *snapshot, size_t *len);

#endif
