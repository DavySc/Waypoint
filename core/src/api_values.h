#ifndef WP_API_VALUES_H
#define WP_API_VALUES_H

#include "waypoint.h"
#include "day.h"
#include <stdbool.h>

/* From core/include/waypoint.h: wp_id { char text[18]; }, wp_day { char text[11]; }.
   True when the value holds a NUL-terminated id of a task or step, or a
   day by section 2.  A shell's value is outside input (MEM-4): check the
   NUL inside the array before reading as a string. */
bool wp_api_values_task_id(const wp_id *id);
bool wp_api_values_step_id(const wp_id *id);
bool wp_api_values_segment_id(const wp_id *id); /* `g` and 16 lowercase hex digits (2.3) */
bool wp_api_values_day(const wp_day *day, wp_date *out);

#endif /* WP_API_VALUES_H */
