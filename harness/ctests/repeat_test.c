/* Checks of core/src/repeat.c (SPEC 2.7; docs/PLAN.md "Repeating tasks", D-R-2, D-R-3) at its
   edges: a rule that is none (WP_REPEAT_NEVER, a value outside the enum) has no rule day after
   the first and no name, and the names and rules map one to one.  The rule days and ids of real series are checked
   through the vectors of items and api_ui4. */
// covers: 2.7
#include "repeat.h"
#include "vec.h"

int main(void)
{
    const wp_repeat_rule never = {WP_REPEAT_NEVER, false, {2026, 12, 1}};
    const wp_repeat_rule other = {(wp_repeat)9, false, {2026, 12, 1}};
    const wp_date first = wp_day_today(2026, 12, 1);
    const wp_date later = wp_day_today(2026, 12, 8);
    /* The first day is a rule day of any rule (callers ask only for series); no later day is. */
    vec_check(!wp_repeat_rule_day(&never, first, later), NULL, "2.7",
              "a task that does not repeat has rule days after its first");
    vec_check(!wp_repeat_rule_day(&other, first, later), NULL, "2.7",
              "a rule outside the enum has rule days after its first");
    vec_check(wp_repeat_every_name(WP_REPEAT_NEVER) == NULL &&
                  wp_repeat_every_name((wp_repeat)9) == NULL &&
                  wp_repeat_every_name((wp_repeat)-1) == NULL,
              NULL, "2.1", "a name for a rule that is none");
    for (int r = WP_REPEAT_DAY; r <= WP_REPEAT_MONTH; r++) {
        const char *name = wp_repeat_every_name((wp_repeat)r);
        vec_check(name != NULL &&
                      wp_repeat_every_of((const uint8_t *)name, strlen(name)) == (wp_repeat)r,
                  NULL, "2.1", "the name of rule %d does not give it back", r);
        const wp_repeat_rule rule = {(wp_repeat)r, false, {2026, 12, 1}};
        vec_check(wp_repeat_rule_day(&rule, first, first), NULL, "2.7",
                  "the first day is no rule day of rule %d", r);
    }
    vec_check(wp_repeat_every_of((const uint8_t *)"year", 4) == WP_REPEAT_NEVER, NULL, "2.1",
              "\"year\" is a rule");
    return vec_done("repeat");
}
