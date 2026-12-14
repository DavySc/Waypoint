"""Reference for the export: SPEC.md section 12 (12.2 to 12.4).

A mixin for `Install` (install.py).  The text is recomputed from the cache
on each call; reading it changes nothing.
"""

import datetime

HEADER = ("type", "id", "task", "title", "icon", "priority", "day", "part", "start",
          "length_min", "measured_min", "done", "done_utc", "created_utc")
PRIORITIES = ("none", "low", "medium", "high")
PARTS = ("Anytime", "Morning", "Afternoon", "Evening")
BOM = "﻿"
EOL = "\r\n"


def quote(field):
    """12.4: a field as written."""
    if any(c in field for c in ',"\r\n'):
        return '"' + field.replace('"', '""') + '"'
    return field


def utc_text(t):
    """12.3: a time as UTC `YYYY-MM-DD HH:MM:SS`, seconds rounded down; a
    year past 9999 has more digits (times go to 2^53 ms, 2.1)."""
    days, ms = divmod(t, 86400000)
    seconds = ms // 1000
    # The proleptic Gregorian calendar repeats every 400 years, 146097 days.
    cycles, rest = divmod(days, 146097)
    date = datetime.date(1970, 1, 1) + datetime.timedelta(days=rest)
    year = date.year + 400 * cycles
    return "%04d-%02d-%02d %02d:%02d:%02d" % (year, date.month, date.day, seconds // 3600,
                                              seconds // 60 % 60, seconds % 60)


def hhmm(start):
    return "%02d:%02d" % (start // 60, start % 60)


def line(fields):
    return ",".join(quote(f) for f in fields) + EOL


class Export:

    def _export_tasks(self):
        """12.2: the visible tasks in export order."""
        visible = [t for t in self.task_ids() if self.visible(t)]
        placed = sorted({self.value(t, "place")["day"] for t in visible
                         if self.value(t, "place") is not None})
        have = set(visible)
        out = []
        for day in placed:
            for part in self.day_parts(day):
                # 12.2: of the occurrences of a day (2.7), those the cache
                # has an entry for.
                out.extend(t for t in part if t in have)
        rest = [t for t in visible if self.value(t, "place") is None]
        rest.sort(key=lambda t: (self.value(t, "created"), t.encode()))
        return out + rest

    def _task_fields(self, task):
        place = self.value(task, "place")
        done = self.value(task, "done")
        length = self.value(task, "len")
        return ("task", task, "", self.value(task, "title"), self.value(task, "icon"),
                PRIORITIES[self.value(task, "prio")],
                place["day"] if place is not None else "",
                PARTS[place["part"]] if place is not None else "",
                hhmm(place["start"]) if place is not None and place["start"] is not None else "",
                str(length) if length > 0 else "",
                str(self.measured_minutes(task)),
                "yes" if done is not None else "",
                utc_text(done) if done is not None else "",
                utc_text(self.value(task, "created")))

    def _step_fields(self, task, step):
        return ("step", step, task, self.value(step, "title"), self.value(step, "icon"),
                "", "", "", "", "", "", "yes" if self.step_ticked(task, step) else "", "", "")

    def export_text(self):
        """12.2: the export text, as a str (the caller encodes it as UTF-8)."""
        out = [BOM, line(HEADER)]
        for task in self._export_tasks():
            out.append(line(self._task_fields(task)))
            for step in self.steps(task):
                out.append(line(self._step_fields(task, step)))
        return "".join(out)
