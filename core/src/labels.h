#ifndef WP_LABELS_H
#define WP_LABELS_H

/* core/src/labels.h: fixed texts of what is shown.  Every pointer is
   static. */
#include "buf.h"

const char *wp_labels_part(int part);     /* 10.2: "Anytime", "Morning", "Afternoon", "Evening" */
const char *wp_labels_group(int prio);    /* 4.1: 3 "High", 2 "Medium", 1 "Low", 0 "To-do" */
const char *wp_labels_done_group(void);   /* 4.1: "Done" */
const char *wp_labels_priority(int prio); /* 10.7: 3 "High", 2 "Medium", 1 "Low", 0 NULL */
#define WP_LABEL_UNAVAILABLE "Folder unavailable"         /* 1.10 */
#define WP_LABEL_CLOCK_WRONG "A device clock looks wrong" /* 1.14 */
#define WP_LABEL_FOLDER_ERROR "Cannot use this folder"    /* 3.10 */
#define WP_LABEL_QUESTION "Did you forget this timer?"    /* 6.5 */
#define WP_LABEL_HOW_LONG "how long?"                     /* 6.6, 10.7 text 5 */
#define WP_LABEL_HOW_LONG_FIELD "How long did it take?"   /* 6.6 */
/* 10.7 text 4: append "k/n", both in plain decimal digits. */
wp_err wp_labels_steps(wp_buf *out, size_t done, size_t total);

#endif /* WP_LABELS_H */
