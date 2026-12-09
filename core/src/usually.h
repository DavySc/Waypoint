#ifndef WP_USUALLY_H
#define WP_USUALLY_H

#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 8.3: U from the measured minutes (each >= 1) of the three samples of
   8.2, in any order: the middle one, rounded as 8.3 says. */
int wp_usually_round(const int64_t samples[3]);

typedef enum wp_usually_note_kind {
    WP_USUALLY_NOTE_NONE = 0, /* no note */
    WP_USUALLY_NOTE_GUESS,    /* "guess" in grey, not tappable */
    WP_USUALLY_NOTE_AMBER,    /* "usually N" in amber, tappable */
    WP_USUALLY_NOTE_GREY      /* "usually N" in grey, tappable */
} wp_usually_note_kind;

/* 8.4 for a visible task whose done is null, with length `len` and kept
   value `kept` (both 0..1440).  `has_usual` is false when the task has no
   "usually" (fewer than three samples); then `usual` is not read. */
wp_usually_note_kind wp_usually_note(int len, int kept, bool has_usual, int usual);

/* 8.4: append the note's text without its leading "· ": "guess" or
   "usually N" (N = usual).  Appends nothing for WP_USUALLY_NOTE_NONE. */
wp_err wp_usually_note_text(wp_buf *out, wp_usually_note_kind kind, int usual);

#endif /* WP_USUALLY_H */
