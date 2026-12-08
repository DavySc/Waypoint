/* Checks of WO-1.18 (core/src/api_values.h): fixed-size values a shell
   passes in are outside input (MEM-4). */
// covers: 0.3
#include "api_values.h"
#include "vec.h"

int main(void)
{
    wp_id id;
    /* No NUL anywhere: invalid, and nothing past the array is read (ASan). */
    memset(id.text, 'a', sizeof id.text);
    vec_check(!wp_api_values_task_id(&id) && !wp_api_values_step_id(&id), NULL, "0.3",
              "id without NUL");
    memcpy(id.text, "t0123456789abcdef", 18);
    vec_check(wp_api_values_task_id(&id) && !wp_api_values_step_id(&id), NULL, "0.3", "task id");
    memcpy(id.text, "s0123456789abcdef", 18);
    vec_check(!wp_api_values_task_id(&id) && wp_api_values_step_id(&id), NULL, "0.3", "step id");
    const char *bad[] = {"g0123456789abcdef", "r0123456789abcdef", "settings", "",
                         "t0123456789ABCDEF", "t0123456789abcde"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memset(id.text, 0, sizeof id.text);
        memcpy(id.text, bad[i], strlen(bad[i]));
        vec_check(!wp_api_values_task_id(&id) && !wp_api_values_step_id(&id), NULL, "0.3",
                  "%s accepted", bad[i]);
    }
    /* A NUL at every position of a task id. */
    for (size_t k = 0; k < sizeof id.text; k++) {
        memcpy(id.text, "t0123456789abcdef", 18);
        id.text[k] = '\0';
        vec_check(wp_api_values_task_id(&id) == (k == 17), NULL, "0.3", "NUL at %zu", k);
    }

    wp_day day;
    wp_date d = {0, 0, 0};
    memset(day.text, '1', sizeof day.text);
    vec_check(!wp_api_values_day(&day, &d), NULL, "0.3", "day without NUL");
    memcpy(day.text, "2026-12-07", 11);
    vec_check(wp_api_values_day(&day, &d) && d.year == 2026 && d.month == 12 && d.day == 7, NULL,
              "0.3", "2026-12-07");
    memcpy(day.text, "2026-02-30", 11);
    vec_check(!wp_api_values_day(&day, &d), NULL, "0.3", "2026-02-30 accepted");
    for (size_t k = 0; k < sizeof day.text; k++) {
        memcpy(day.text, "2026-12-07", 11);
        day.text[k] = '\0';
        vec_check(wp_api_values_day(&day, &d) == (k == 10), NULL, "0.3", "NUL at %zu", k);
    }
    return vec_done("api_values");
}
