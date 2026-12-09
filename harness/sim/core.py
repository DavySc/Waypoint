"""The simulator's Host and Install for the C core (HARNESS.md layer 4,
docs/PLAN.md H15 and H15b), through its shared library (H12,
WAYPOINT_CORE_LIB).

The run kinds a core can take grow with it: "store", "store-rough" and
"store-shared" need the store alone (M2: the only user action is
Install.edit, wp_test_edit); "m4", "m4-rough" and "m4-shared" need the
user actions of sections 3, 5.6 and 7.3 (wp_test_user_action), the day
line, the offers and Undo on offer (wp_test_day, wp_test_offers,
wp_test_undo_offered) and the screen (M4).  The calls of the other kinds
(the timer of section 6) fail until the core has them.
"""

import json
import re

from harness.compare.core_adapter import (
    USER_ACTIONS, Core, HarnessError, cache_file, read_cache_file)
from harness.reference import items
from harness.sim.adapter import Host, Install

HH_MM = re.compile(r"([0-9]{2}):([0-9]{2})")
FAR = 400           # days the Day view is stepped at most to find a task's card


class CoreHost(Host):
    def __init__(self, library_path, new_core=None):
        self.library_path = library_path
        self.new_core = new_core or (lambda: Core(library_path))

    def start(self, clock, rng, private, disk):
        core = self.new_core()
        core.start(clock, rng, private, disk)
        return CoreInstall(core, private)

    def _peek(self, private):
        return read_cache_file(self.library_path, cache_file(private))

    def cache_token(self, private):
        """The generation of the cache file (1.9: a new one for every
        cache made), as an object that stays the same while it does."""
        found = self._peek(private)
        if found is None:
            return None
        generation = found[0]
        token = getattr(private, "core_cache_token", None)
        if token is None or token[0] != generation:
            token = (generation, object())
            private.core_cache_token = token
        return token[1]

    def positions(self, private):
        found = self._peek(private)
        return None if found is None else dict(found[1])


def _user_action(name):
    def call(self, *args):
        return self.core.user_action(name, *args)
    call.__name__ = name
    return call


def card_start(card):
    """4.4 as the card shows it: its first text when that is a start time
    (10.7, HH:MM), else None."""
    if card["texts"]:
        found = HH_MM.fullmatch(card["texts"][0]["text"] or "")
        if found:
            return int(found.group(1)) * 60 + int(found.group(2))
    return None


class CoreInstall(Install):
    def __init__(self, core, private):
        self.core = core
        self.private = private
        self._seen = None               # (core.calls, todo ids, {task: start})

    @property
    def exit(self):
        exit = self.core.exit
        return None if exit == "died" else exit

    def read_pass(self):
        self.core.read_pass()

    def thirty_seconds(self):
        self.core.thirty_seconds_passed()

    def time_passed(self):
        # M2 has no wp_time_passed; section 1 needs none (a store does
        # nothing when only time passes).
        try:
            self.core.lib.wp_time_passed
        except AttributeError:
            return
        self.core.time_passed()

    def change_folder(self, path):
        # 0.1: the control is shown in Settings only (WO-3.12 tests it).
        # A core from before the views (M2) has no wp_show_view and no test.
        if hasattr(self.core.lib, "wp_show_view"):
            self.core.press("show_view", "settings")
        self.core.press("change_folder", path)
        return self.core.exit

    def edit(self, writes):
        return self.core.edit(writes)

    def install_id(self):
        return (self.private.get(Core.INSTALL_ID_KEY) or b"").decode("ascii")

    def entries(self):
        return {key: ((l, c, d), value)
                for key, (l, c, d, value) in self.core.each_entry().items()}

    def newest_lc(self):
        return self.core.newest_lc()

    def unavailable(self):
        return self.core.store_shown()[0]

    # ---- sections 5 and 7 (H15b) -------------------------------------------

    def undo_offered(self, task, field):
        return self.core.undo_offered(task, field)

    def day_line(self, day):
        _, text, amber = self.core.day(day)
        return text, amber

    def offers(self, day):
        return self.core.offers(day)

    def todo_list(self):
        return list(self._shown()[0])

    def start_shown(self, task):
        return self._shown()[1].get(task)

    def _shown(self):
        """What the To-do view and the Day views show of every task: the
        ids on the To-do list, and the start time on each card.  Read from
        the screen (wp_screen_now) by going to the views as a user would;
        no action that changes anything is made, so it is read again only
        after a call that may have changed what is shown.  Which days to
        look at is taken from the effective places (a task's card is
        looked for on the day of its place, which is where 4.2 shows it);
        what each card shows is the screen's."""
        if self._seen is not None and self._seen[0] == self.core.calls:
            return self._seen[1:]
        self.core.press("show_view", "todo")
        screen = self.core.screen()
        todo, starts = [], {}
        for group in screen["todo"]["groups"]:
            for card in group["cards"]:
                todo.append(card["task"])
                starts[card["task"]] = card_start(card)
        days = set()
        for item, field in self.core.each_entry():
            if field == "place" and item.startswith("t"):
                place = json.loads(self.core.value(item, "place"))
                if place is not None:
                    days.add(place["day"])
        if days:
            self.core.press("show_view", "day")
            self.core.press("show_today")
            for day in sorted(days):
                for card in self._day_cards(day):
                    starts[card["task"]] = card_start(card)
        self._seen = (self.core.calls, todo, starts)
        return todo, starts

    def _day_cards(self, day):
        """The cards of the Day view of `day`, reached with the previous
        and next day controls from the day shown."""
        screen = self.core.screen()
        shown = screen["day"]["day"]
        steps = (items.to_date(day) - items.to_date(shown)).days
        if abs(steps) > FAR:
            raise HarnessError("a card on %s, %d days from the day shown" % (day, steps))
        for _ in range(abs(steps)):
            self.core.press("show_next_day" if steps > 0 else "show_previous_day")
        screen = self.core.screen()
        if screen["day"]["day"] != day:
            raise HarnessError("the Day view shows %s, not %s" % (screen["day"]["day"], day))
        return [card for part in screen["day"]["parts"] for card in part["cards"]]


for _name in USER_ACTIONS:
    setattr(CoreInstall, _name, _user_action(_name))
