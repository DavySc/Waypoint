"""Reference for the suggested tasks: SPEC.md 4.5 and 3.11.

A mixin for `Install` (install.py).  The suggestions are recomputed from
the cache on each question; the page and the added tasks are memory only
(kept in `ui`, views.py `Ui`).
"""

import datetime

from harness.reference import items
from harness.reference.usually import title_key

RECENT = 28                     # 4.5: the recent days
WEEKDAY_DAYS = 3                # 4.5 kind 2: at least 3 recent days
PART_DAYS = 4                   # 4.5 kind 3: at least 4 recent days
PAGE = 3                        # 4.5: pages of three
PART_REASONS = {1: "Usual in the morning", 2: "Usual in the afternoon",
                3: "Usual in the evening"}
HEADING = "Suggested tasks"
LINE = "From your own history"


def recent_days(today):
    """4.5: the 28 days before `today` that exist (from 1970-01-01)."""
    date = items.to_date(today)
    out = []
    for back in range(1, RECENT + 1):
        if date.toordinal() - back < items.FIRST_DAY.toordinal():
            break
        out.append(items.to_day(date - datetime.timedelta(days=back)))
    return out


class Suggest:

    # ---- the memory-only state -------------------------------------------

    def _suggest_state(self):
        """The page and the added tasks, forgotten when the local date has
        changed (9.1)."""
        ui = self.ui
        if ui.suggest_day != self.today():
            ui.suggest_day = self.today()
            ui.suggest_page = 0
            ui.suggest_added = []
        return ui

    def _counting(self):
        """4.5: the added tasks that count, as (task, key)."""
        return [(t, k) for t, k in self._suggest_state().suggest_added
                if self.visible(t) and self.value(t, "place") is None
                and self.value(t, "done") is None and self.key(t) == k]

    # ---- the candidates ----------------------------------------------------

    def _rows(self):
        """Each visible task once, as {id: (place, done, created, key)}:
        what 4.5 reads of it, read once per computation."""
        return {t: (self.value(t, "place"), self.value(t, "done"),
                    self.value(t, "created"), self.key(t))
                for t in self.task_ids() if self.visible(t)}

    def _latest(self, rows, tasks):
        """4.5: the greatest place.day, then done, then id."""
        return max(tasks, key=lambda t: (rows[t][0]["day"], rows[t][1], t.encode()))

    def _taken(self, rows, counting, today):
        """4.5: the keys that are taken."""
        start = self.today_start()
        taken = set()
        for t, (place, done, _, key) in rows.items():
            if t in counting:
                continue
            on_list = place is None and (done is None or done >= start)
            if on_list or (place is not None and place["day"] >= today):
                taken.add(key)
        # A series that still repeats (2.7; docs/PLAN.md D-R-17): it is not
        # visible, so it has no row.
        for s in self.task_ids():
            if self.live_series(s) and self.still_repeats(s, today):
                taken.add(self.key(s))
        return taken

    def open_steps(self, task):
        """4.3: the steps of `task` that are not ticked on it (an occurrence
        has its own ticks of its series' steps, 2.7)."""
        return [s for s in self.steps(task) if not self.step_ticked(task, s)]

    def series_created(self):
        """4.5 (docs/PLAN.md D-R-17): the key and `created` of each series
        whose occurrences can be visible; it counts for them in the test
        of the next steps."""
        return [(self.key(s), self.value(s, "created"))
                for s in self.task_ids() if self.live_series(s)]

    def candidates(self, rows=None, counting=None):
        """4.5: [{"title", "icon", "len", "reason", "key"}, ...] in order."""
        rows = self._rows() if rows is None else rows
        counting = {t for t, _ in self._counting()} if counting is None else counting
        today = self.today()
        recent = set(recent_days(today))
        out = []

        # 1. Next steps.
        created_by_key = {}
        for t, (_, _, created, k) in rows.items():
            if t not in counting:
                created_by_key[k] = max(created_by_key.get(k, -1), created)
        for k, created in self.series_created():
            created_by_key[k] = max(created_by_key.get(k, -1), created)
        nexts = []
        for x, (place, done, created, _) in rows.items():
            if done is not None:
                continue
            if place is not None and place["day"] != today and place["day"] not in recent:
                continue
            steps = self.steps(x)
            open_steps = self.open_steps(x)
            if not open_steps or len(open_steps) == len(steps):
                continue
            title = self.value(open_steps[0], "title")
            key = title_key(title)
            if created_by_key.get(key, -1) > created:
                continue
            nexts.append((x, title, key))
        nexts.sort(key=lambda e: (-rows[e[0]][2], e[0].encode()))
        for x, title, key in nexts:
            out.append({"title": title, "icon": self.value(x, "icon"), "len": 0,
                        "reason": "Next step of " + self.value(x, "title"), "key": key})

        # The history tasks.
        history = [t for t, (place, done, _, _) in rows.items()
                   if done is not None and place is not None and place["day"] in recent]

        # 2. Weekdays.
        weekdays = [items.weekday(today)]
        if items.day_after(today) is not None:
            weekdays.append(items.weekday(items.day_after(today)))
        for w in weekdays:
            by_key = {}
            for t in history:
                if items.weekday(rows[t][0]["day"]) == w:
                    by_key.setdefault(rows[t][3], []).append(t)
            found = []
            for k, tasks in by_key.items():
                days = len({rows[t][0]["day"] for t in tasks})
                if days >= WEEKDAY_DAYS:
                    found.append((-days, k.encode(), k, self._latest(rows, tasks)))
            for _, _, k, t in sorted(found):
                out.append({"title": self.value(t, "title"), "icon": self.value(t, "icon"),
                            "len": self.value(t, "len"), "reason": "Usual on %ss" % w,
                            "key": k})

        # 3. Parts.
        by_part = {}
        for t in history:
            part = rows[t][0]["part"]
            if part > 0:
                by_part.setdefault((rows[t][3], part), []).append(t)
        found = []
        for (k, part), tasks in by_part.items():
            days = len({rows[t][0]["day"] for t in tasks})
            if days >= PART_DAYS:
                found.append((-days, part, k.encode(), k, self._latest(rows, tasks)))
        for _, part, _, k, t in sorted(found):
            out.append({"title": self.value(t, "title"), "icon": self.value(t, "icon"),
                        "len": self.value(t, "len"), "reason": PART_REASONS[part], "key": k})
        return out

    def suggestions(self):
        """4.5: the candidates without the taken keys and the repeats."""
        rows = self._rows()
        counting = {t for t, _ in self._counting()}
        taken = self._taken(rows, counting, self.today())
        seen = set()
        out = []
        for c in self.candidates(rows, counting):
            if c["key"] in taken or c["key"] in seen:
                continue
            seen.add(c["key"])
            out.append(c)
        return out

    def _page(self, n):
        """4.5: the page, set to 0 when 3 x page is not below n."""
        ui = self._suggest_state()
        if PAGE * ui.suggest_page >= n:
            ui.suggest_page = 0
        return ui.suggest_page

    def shown_suggestions(self):
        """4.5: the suggestions of the page shown, each with "added"."""
        all_ = self.suggestions()
        page = self._page(len(all_))
        added = {k for _, k in self._counting()}
        return [dict(s, added=s["key"] in added)
                for s in all_[PAGE * page:PAGE * page + PAGE]]

    def suggestion_shown(self, title, reason, added):
        """0.1: a suggestion with the key of `title` and `reason` is on the
        page shown, added or not as `added` says."""
        key = title_key(items.entered_text(title)) if isinstance(title, str) else None
        return any(s["key"] == key and s["reason"] == reason and s["added"] == added
                   for s in self.shown_suggestions())

    # ---- the controls (3.11, 4.5) ------------------------------------------

    def add_suggestion(self, title, reason):
        """3.11: add the shown suggestion with the key of `title`."""
        key = title_key(title)
        s = next(s for s in self.shown_suggestions()
                 if s["key"] == key and s["reason"] == reason)
        now = self.now()
        task = "t" + self.rng.bytes(8).hex()
        # 3.11: the U of the key, computed before the edit, else the
        # suggestion's own length.
        usual = self.key_usually(title_key(s["title"]))
        writes = [(task, "created", now), (task, "title", s["title"]),
                  (task, "icon", s["icon"]),
                  (task, "len", s["len"] if usual is None else usual)]
        outcome = self._act(now, writes, creating=True, fill_slots=False)
        if outcome == "written":
            self._suggest_state().suggest_added.append((task, key))
        return task

    def take_back_suggestion(self, title, reason):
        """3.11: delete every added task that counts with that key."""
        key = title_key(title)
        tasks = sorted((t for t, k in self._counting() if k == key), key=str.encode)
        now = self.now()
        writes = []
        for t in tasks:
            writes += [(t, "deleted", True)] + self._timer_rule(t, now)
        self._act(now, writes)

    def show_other_suggestions(self):
        """4.5: the next page, or 0 after the last; the added tasks go."""
        n = len(self.suggestions())
        ui = self._suggest_state()
        s = self._page(n)
        ui.suggest_page = s + 1 if PAGE * (s + 1) < n else 0
        ui.suggest_added = []
