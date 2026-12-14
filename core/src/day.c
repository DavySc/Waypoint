#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "day.h"
#include "err.h"

#define WP_DAY_FIRST_YEAR 1970
#define WP_DAY_LAST_YEAR 9999
/* Day number of 9999-12-31, counted from 1970-01-01 as day 0. */
#define WP_DAY_LAST_NUMBER 2932896
/* 1970-01-01 was a Thursday; Monday is 0. */
#define WP_DAY_EPOCH_WEEKDAY 3

static const char *const WP_DAY_WEEKDAY_NAMES[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                                    "Friday", "Saturday", "Sunday"};

static const char *const WP_DAY_MONTH_NAMES[12] = {"January",   "February", "March",    "April",
                                                   "May",       "June",     "July",     "August",
                                                   "September", "October",  "November", "December"};

static bool is_leap(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

/* month is 1..12 and year is a real year. */
static int days_in_month(int year, int month)
{
    static const int lengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && is_leap(year))
        return 29;
    return lengths[month - 1];
}

/* Reads n decimal digits; false if any byte is not a digit. */
static bool read_digits(const uint8_t *s, size_t n, int *out)
{
    int value = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = s[i];
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + (int)(c - '0');
    }
    *out = value;
    return true;
}

/* Days from 1970-01-01 (day 0) to a real date; plain calendar arithmetic. */
static int64_t day_number(wp_date d)
{
    int64_t y = (int64_t)d.year - (d.month <= 2 ? 1 : 0);
    int64_t era = y / 400;
    int64_t yoe = y - era * 400;
    int64_t mp = d.month > 2 ? (int64_t)d.month - 3 : (int64_t)d.month + 9;
    int64_t doy = (153 * mp + 2) / 5 + (int64_t)d.day - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Inverse of day_number, for day numbers 0..WP_DAY_LAST_NUMBER. */
static wp_date date_of_number(int64_t n)
{
    int64_t z = n + 719468;
    int64_t era = z / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t day = doy - (153 * mp + 2) / 5 + 1;
    int64_t month = mp < 10 ? mp + 3 : mp - 9;
    int64_t year = yoe + era * 400 + (month <= 2 ? 1 : 0);
    wp_date d = {(int)year, (int)month, (int)day};
    return d;
}

bool wp_day_parse(const uint8_t *s, size_t len, wp_date *out)
{
    if (s == NULL || len != 10)
        return false;
    if (s[4] != '-' || s[7] != '-')
        return false;
    int year = 0, month = 0, day = 0;
    if (!read_digits(s, 4, &year) || !read_digits(s + 5, 2, &month) || !read_digits(s + 8, 2, &day))
        return false;
    if (year < WP_DAY_FIRST_YEAR || year > WP_DAY_LAST_YEAR)
        return false;
    if (month < 1 || month > 12)
        return false;
    if (day < 1 || day > days_in_month(year, month))
        return false;
    out->year = year;
    out->month = month;
    out->day = day;
    return true;
}

void wp_day_format(wp_date d, char out[11])
{
    out[0] = (char)('0' + d.year / 1000 % 10);
    out[1] = (char)('0' + d.year / 100 % 10);
    out[2] = (char)('0' + d.year / 10 % 10);
    out[3] = (char)('0' + d.year % 10);
    out[4] = '-';
    out[5] = (char)('0' + d.month / 10 % 10);
    out[6] = (char)('0' + d.month % 10);
    out[7] = '-';
    out[8] = (char)('0' + d.day / 10 % 10);
    out[9] = (char)('0' + d.day % 10);
    out[10] = '\0';
}

int wp_day_replaced(int year)
{
    return year < WP_DAY_FIRST_YEAR ? -1 : year > WP_DAY_LAST_YEAR ? 1 : 0;
}

wp_date wp_day_today(int year, int month, int day)
{
    wp_date d = {WP_DAY_FIRST_YEAR, 1, 1};
    if (year < WP_DAY_FIRST_YEAR)
        return d;
    if (year > WP_DAY_LAST_YEAR) {
        d.year = WP_DAY_LAST_YEAR;
        d.month = 12;
        d.day = 31;
        return d;
    }
    if (month < 1)
        month = 1;
    if (month > 12)
        month = 12;
    if (day < 1)
        day = 1;
    if (day > days_in_month(year, month))
        day = days_in_month(year, month);
    d.year = year;
    d.month = month;
    d.day = day;
    return d;
}

int wp_day_month_length(wp_date d)
{
    return days_in_month(d.year, d.month);
}

int wp_day_weekday(wp_date d)
{
    int64_t n = day_number(d) + WP_DAY_EPOCH_WEEKDAY;
    return (int)(((n % 7) + 7) % 7);
}

bool wp_day_next(wp_date d, wp_date *out)
{
    int64_t n = day_number(d);
    if (n >= WP_DAY_LAST_NUMBER)
        return false;
    *out = date_of_number(n + 1);
    return true;
}

bool wp_day_prev(wp_date d, wp_date *out)
{
    int64_t n = day_number(d);
    if (n <= 0)
        return false;
    *out = date_of_number(n - 1);
    return true;
}

int wp_day_compare(wp_date a, wp_date b)
{
    if (a.year != b.year)
        return a.year < b.year ? -1 : 1;
    if (a.month != b.month)
        return a.month < b.month ? -1 : 1;
    if (a.day != b.day)
        return a.day < b.day ? -1 : 1;
    return 0;
}

const char *wp_day_weekday_name(int weekday)
{
    WP_ASSERT(weekday >= 0 && weekday < 7);
    return WP_DAY_WEEKDAY_NAMES[weekday];
}

wp_err wp_day_long_text(wp_buf *out, wp_date d)
{
    char text[32];
    size_t n = 0;
    if (d.day >= 10)
        text[n++] = (char)('0' + d.day / 10);
    text[n++] = (char)('0' + d.day % 10);
    text[n++] = ' ';
    WP_ASSERT(d.month >= 1 && d.month <= 12);
    const char *month = WP_DAY_MONTH_NAMES[d.month - 1];
    for (size_t i = 0; month[i] != '\0'; i++)
        text[n++] = month[i];
    text[n++] = ' ';
    text[n++] = (char)('0' + d.year / 1000 % 10);
    text[n++] = (char)('0' + d.year / 100 % 10);
    text[n++] = (char)('0' + d.year / 10 % 10);
    text[n++] = (char)('0' + d.year % 10);
    text[n] = '\0';
    return wp_buf_append_str(out, text);
}
