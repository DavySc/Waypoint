#include "repeat.h"

#include <string.h>

static const char *const every_names[] = {"day", "weekday", "week", "month"};

void wp_repeat_occ_id(const wp_id *series, wp_date day, wp_id *out)
{
    char text[11];
    wp_day_format(day, text);
    uint64_t h = 0xcbf29ce484222325u;
    for (size_t i = 0; i < 17; i++) {
        h ^= (uint8_t)series->text[i];
        h *= 0x100000001b3u;
    }
    for (size_t i = 0; i < 10; i++) {
        h ^= (uint8_t)text[i];
        h *= 0x100000001b3u;
    }
    static const char hex[] = "0123456789abcdef";
    memset(out, 0, sizeof *out);
    out->text[0] = 't';
    for (size_t i = 0; i < 16; i++)
        out->text[1 + i] = hex[(h >> (60 - 4 * i)) & 0xfu];
}

bool wp_repeat_rule_day(const wp_repeat_rule *rule, wp_date first, wp_date day)
{
    const int c = wp_day_compare(day, first);
    if (c < 0 || (rule->has_until && wp_day_compare(day, rule->until) > 0))
        return false;
    if (c == 0)
        return true;
    switch (rule->every) {
    case WP_REPEAT_DAY:
        return true;
    case WP_REPEAT_WEEKDAY:
        return wp_day_weekday(day) < 5;
    case WP_REPEAT_WEEK:
        return wp_day_weekday(day) == wp_day_weekday(first);
    case WP_REPEAT_MONTH: {
        const int last = wp_day_month_length(day);
        return day.day == (first.day < last ? first.day : last);
    }
    case WP_REPEAT_NEVER:
    default:
        return false;
    }
}

const char *wp_repeat_every_name(wp_repeat every)
{
    if (every < WP_REPEAT_DAY || every > WP_REPEAT_MONTH)
        return NULL;
    return every_names[every - WP_REPEAT_DAY];
}

wp_repeat wp_repeat_every_of(const uint8_t *name, size_t len)
{
    for (int k = 0; k < 4; k++)
        if (strlen(every_names[k]) == len && memcmp(every_names[k], name, len) == 0)
            return (wp_repeat)(WP_REPEAT_DAY + k);
    return WP_REPEAT_NEVER;
}
