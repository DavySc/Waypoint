#include "api_values.h"

#include <string.h>

#include "id.h"

/* The length of a fixed-size value up to its first NUL.  False when the
   array holds no NUL at all (MEM-3: the NUL is searched inside the array). */
static bool wp_api_text_length(const char *text, size_t cap, size_t *len)
{
    const char *nul = memchr(text, '\0', cap);
    if (nul == NULL) {
        return false;
    }
    *len = (size_t)(nul - text);
    return true;
}

bool wp_api_values_task_id(const wp_id *id)
{
    size_t len = 0;
    if (!wp_api_text_length(id->text, sizeof id->text, &len)) {
        return false;
    }
    return wp_id_kind((const uint8_t *)id->text, len) == WP_KIND_TASK;
}

bool wp_api_values_step_id(const wp_id *id)
{
    size_t len = 0;
    if (!wp_api_text_length(id->text, sizeof id->text, &len)) {
        return false;
    }
    return wp_id_kind((const uint8_t *)id->text, len) == WP_KIND_STEP;
}

bool wp_api_values_segment_id(const wp_id *id)
{
    size_t len = 0;
    if (!wp_api_text_length(id->text, sizeof id->text, &len)) {
        return false;
    }
    return wp_id_kind((const uint8_t *)id->text, len) == WP_KIND_SEGMENT;
}

bool wp_api_values_day(const wp_day *day, wp_date *out)
{
    size_t len = 0;
    wp_date parsed;
    if (!wp_api_text_length(day->text, sizeof day->text, &len)) {
        return false;
    }
    if (!wp_day_parse((const uint8_t *)day->text, len, &parsed)) {
        return false;
    }
    *out = parsed;
    return true;
}
