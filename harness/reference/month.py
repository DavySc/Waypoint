"""Reference for the Month view: SPEC.md 10.9 (and its parts of 10.2).

A mixin for `Install` (install.py).  `ui.month` (views.py) is the first
day of the month shown, "YYYY-MM-01", while the Month view is shown, and
None in every other view (10.9: the Month view keeps no month while
another view is shown).
"""

import datetime

from harness.reference import items
from harness.reference.screen import MONTHS

WEEKDAY_HEADINGS = ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")      # 10.9
FIRST_MONTH = "1970-01-01"
LAST_MONTH = "9999-12-01"


def month_of(day):
    """The first day of the month that holds `day`."""
    return day[:8] + "01"


def month_after(month):
    """The next month, or None after December 9999."""
    if month == LAST_MONTH:
        return None
    year, m = int(month[:4]), int(month[5:7])
    return "%04d-%02d-01" % ((year, m + 1) if m < 12 else (year + 1, 1))


def month_before(month):
    """The previous month, or None before January 1970."""
    if month == FIRST_MONTH:
        return None
    year, m = int(month[:4]), int(month[5:7])
    return "%04d-%02d-01" % ((year, m - 1) if m > 1 else (year - 1, 12))


def month_title(month):
    """10.9: "December 2026"."""
    return "%s %s" % (MONTHS[int(month[5:7]) - 1], month[:4])


def month_grid(month):
    """10.9: the places of the grid, Monday first, in whole weeks from the
    week of the month's first day to the week of its last: a list of
    (datetime.date, in_month).  The dates are plain proleptic dates, also
    those outside 1970-01-01..9999-12-31 (whose places are empty); a date
    past 9999-12-31 is given as None, which Python cannot hold."""
    year, m = int(month[:4]), int(month[5:7])
    first = datetime.date(year, m, 1)
    last = (datetime.date(year + (m == 12), m % 12 + 1, 1) - datetime.timedelta(days=1)
            if (year, m) != (9999, 12) else datetime.date(9999, 12, 31))
    start = first - datetime.timedelta(days=first.weekday())
    places = []
    date = start
    while True:
        places.append((date, date.month == m and date.year == year))
        if date.weekday() == 6 and date >= last:
            return places
        if date == datetime.date.max:
            # December 9999: the rest of the last week is past 9999-12-31.
            places += [(None, False)] * (6 - date.weekday())
            return places
        date += datetime.timedelta(days=1)


class Month:

    def month_days(self):
        """10.9: each place of the grid of the month shown: its day (None
        when empty), and the tasks on it in the order shown."""
        out = []
        for date, in_month in month_grid(self.ui.month):
            if date is None or date < items.FIRST_DAY or date > items.LAST_DAY:
                out.append({"day": None, "in_month": in_month, "tasks": []})
                continue
            day = items.to_day(date)
            out.append({"day": day, "in_month": in_month,
                        "tasks": [t for part in self.day_parts(day) for t in part]})
        return out

    def month_shown_days(self):
        """The days the Month view shows (no empty place)."""
        if self.ui.view != "month":
            return []
        return [d["day"] for d in self.month_days() if d["day"] is not None]

    def chip_shown(self, task):
        """10.9: the task has a chip on a day the Month view shows."""
        if self.ui.view != "month" or task is None or not self.visible(task):
            return False
        place = self.value(task, "place")
        return place is not None and place["day"] in self.month_shown_days()

    def _month(self):
        """The Month view as screen() gives it."""
        today = self.today()
        days = []
        for d in self.month_days():
            if d["day"] is None:
                days.append({"day": None, "number": None, "in_month": d["in_month"],
                             "today": False, "chips": []})
                continue
            days.append({"day": d["day"], "number": str(int(d["day"][8:])),
                         "in_month": d["in_month"], "today": d["day"] == today,
                         "chips": [{"task": t, "icon": self.value(t, "icon"),
                                    "title": self.value(t, "title"),
                                    "ticked": self.value(t, "done") is not None,
                                    "part": self.value(t, "place")["part"]}
                                   for t in d["tasks"]]})
        return {"month": self.ui.month[:7], "title": month_title(self.ui.month), "days": days}
